#include "dyntypes.h"
#include "IndirectAnalyzer.h"

#include "Register.h"
#include "BoundFactCalculator.h"
#include "JumpTableFormatPred.h"
#include "JumpTableIndexPred.h"
#include "SymbolicExpression.h"
#include "IndirectASTVisitor.h"
#include "IA_IAPI.h"
#include "JumpTableBases.h"
#include "debug_parse.h"

#include "CodeObject.h"
#include "Graph.h"

#include "Instruction.h"
#include "InstructionDecoder.h"
#include "SymEval.h"

using namespace Dyninst::ParseAPI;
using namespace Dyninst::InstructionAPI;

static bool IsIndexing(AST::Ptr node, AbsRegion &index) {
    RoseAST::Ptr n = boost::static_pointer_cast<RoseAST>(node);
    if (n->val().op != ROSEOperation::sMultOp &&
        n->val().op != ROSEOperation::uMultOp &&
	n->val().op != ROSEOperation::shiftLOp &&
	n->val().op != ROSEOperation::rotateLOp) return false;
    if (n->child(0)->getID() != AST::V_VariableAST) return false;
    if (n->child(1)->getID() != AST::V_ConstantAST) return false;
    VariableAST::Ptr var = boost::static_pointer_cast<VariableAST>(n->child(0));
    index = var->val().reg;
    return true;
}

static bool IsVariableArgumentFormat(AST::Ptr t, AbsRegion &index) {
    if (t->getID() != AST::V_RoseAST) {
        return false;
    }
    RoseAST::Ptr rt = boost::static_pointer_cast<RoseAST>(t);
    if (rt->val().op != ROSEOperation::addOp) {
        return false;
    }
    if (rt->child(0)->getID() != AST::V_ConstantAST || rt->child(1)->getID() != AST::V_RoseAST) {
        return false;
    }
    RoseAST::Ptr c1 = boost::static_pointer_cast<RoseAST>(rt->child(1));
    if (c1->val().op == ROSEOperation::addOp) {
        if (c1->child(0)->getID() == AST::V_RoseAST && c1->child(1)->getID() == AST::V_ConstantAST) {
	    RoseAST::Ptr lc = boost::static_pointer_cast<RoseAST>(c1->child(0));
	    ConstantAST::Ptr rc = boost::static_pointer_cast<ConstantAST>(c1->child(1));
	    if (lc->val().op == ROSEOperation::invertOp && rc->val().val == 1) {
	        return IsIndexing(lc->child(0), index);
	    }
	}
	return false;
    }
    return IsIndexing(rt->child(1), index);

}
namespace {
class CallTargetPred : public Slicer::Predicates {
public:
    virtual bool endAtPoint(AssignmentPtr a) {
        switch (a->insn().getOperation().getID()) {
            case amdgpu_gfx908_op_S_ADD_U32:
            case amdgpu_gfx908_op_S_ADDC_U32:
            case amdgpu_gfx908_op_S_MOV_B32:
            case amdgpu_gfx908_op_S_MOV_B64:
            case amdgpu_gfx90a_op_S_ADD_U32:
            case amdgpu_gfx90a_op_S_ADDC_U32:
            case amdgpu_gfx90a_op_S_MOV_B32:
            case amdgpu_gfx90a_op_S_MOV_B64:
            case amdgpu_gfx940_op_S_ADD_U32:
            case amdgpu_gfx940_op_S_ADDC_U32:
            case amdgpu_gfx940_op_S_MOV_B32:
            case amdgpu_gfx940_op_S_MOV_B64:
            case amdgpu_gfx950_op_S_ADD_U32:
            case amdgpu_gfx950_op_S_ADDC_U32:
            case amdgpu_gfx950_op_S_MOV_B32:
            case amdgpu_gfx950_op_S_MOV_B64:
                return false;
            default:
                return true;
        }
    }
};
}

bool IndirectControlFlowAnalyzer::ResolveCallTargetBySlicing(Dyninst::Address& target) {

    parsing_printf("Apply call target slicing at %lx for function %s\n", block->last(), func->name().c_str());

    boost::make_lock_guard(*func);

    const unsigned char * buf = (const unsigned char*) block->region()->getPtrToInstruction(block->last());
    InstructionDecoder dec(buf, InstructionDecoder::maxInstructionLength, block->obj()->cs()->getArch());

    Instruction insn = dec.decode();
    AssignmentConverter ac(true, false);
    vector<Assignment::Ptr> assignments;
    ac.convert(insn, block->last(), func, block, assignments);
    if (assignments.empty()) return false;

    Slicer formatSlicer(assignments[0], block, func, true, false);

    SymbolicExpression se;
    se.cs = block->obj()->cs();
    se.cr = block->region();
    CallTargetPred pred;

    GraphPtr slice = formatSlicer.backwardSlice(pred);

    Result_t symRet;
    SymEval::expand(slice, symRet);

    auto old_ast = symRet[assignments[0]];
    if (!old_ast) return false;

    auto new_ast = se.SimplifyAnAST(old_ast, 0, false);
    if (!new_ast || new_ast->getID() != AST::V_ConstantAST) return false;

    ConstantAST::Ptr constAST = boost::static_pointer_cast<ConstantAST>(new_ast);
    target = Address(constAST->val().val);
    parsing_printf("\t call target resolved to %lx\n", target);
    return true;
}

/*
 * Insert edges found into the edges vector, and return true if the vector is non-empty
 *
 * */
bool IndirectControlFlowAnalyzer::NewJumpTableAnalysis(std::vector<std::pair< Address, Dyninst::ParseAPI::EdgeTypeEnum > >& outEdges) {
    
    parsing_printf("Apply indirect control flow analysis at %lx for function %s\n", block->last(), func->name().c_str());
    parsing_printf("Looking for thunk\n");

    boost::make_lock_guard(*func);
//  Find all blocks that reach the block containing the indirect jump
//  This is a prerequisit for finding thunks
    GetAllReachableBlock();
//  Now we try to find all thunks in this function.
//  We pass in the slice because we may need to add new ndoes.
    FindAllThunks();
//  Calculates all blocks that can reach
//  and be reachable from thunk blocks
    ReachFact rf(thunks);

    // Now we start with the indirect jump instruction,
    // to determine the format of the (potential) jump table
    const unsigned char * buf = (const unsigned char*) block->region()->getPtrToInstruction(block->last());
    InstructionDecoder dec(buf, InstructionDecoder::maxInstructionLength, block->obj()->cs()->getArch());

    Instruction insn = dec.decode();
    AssignmentConverter ac(true, false);
    vector<Assignment::Ptr> assignments;
    ac.convert(insn, block->last(), func, block, assignments);

    Slicer formatSlicer(assignments[0], block, func, false, false);

    SymbolicExpression se;
    se.cs = block->obj()->cs();
    se.cr = block->region();
    JumpTableFormatPred jtfp(func, block, rf, thunks, se);

    GraphPtr slice = formatSlicer.backwardSlice(jtfp);
    // If the jump target expression is not in a form we recognize,
    // we do not try to resolve it
    //

    parsing_printf("In function %s, Address %lx, jump target format %s, index loc %s, index variable %s, memory read loc %s, isJumpTableFormat %d\n", 
            func->name().c_str(), 
            block->last(), 
            jtfp.format().c_str(), 
            jtfp.indexLoc ? jtfp.indexLoc->format().c_str() : "null" , 
            jtfp.index.format().c_str(),
            jtfp.memLoc ? jtfp.memLoc->format().c_str() : "null",
	    jtfp.isJumpTableFormat());

    bool variableArguFormat = false;
    if (!jtfp.isJumpTableFormat()) {
        if (jtfp.jumpTargetExpr && func->entry() == block && IsVariableArgumentFormat(jtfp.jumpTargetExpr, jtfp.index)) {
            parsing_printf("\tVariable number of arguments format, index %s\n", jtfp.index.format().c_str());
            variableArguFormat = true;
        } else {
                return false;
        }
    }

    StridedInterval b;
    // Whether the index slice bounded the index.  The fallbacks below (a one-byte read, or
    // 256 entries) are guesses that can run past the table.
    bool boundFromSlice{true};
    if (!variableArguFormat) {
        Slicer indexSlicer(jtfp.indexLoc, jtfp.indexLoc->block(), func, false, false);
	    JumpTableIndexPred jtip(func, block, jtfp.index, se);
	    jtip.setSearchForControlFlowDep(true);
	    slice = indexSlicer.backwardSlice(jtip);
        boundFromSlice = jtip.findBound;

        if (!jtip.findBound && block->obj()->cs()->getArch() != Arch_aarch64) {

            // After the slicing is done, we do one last check to
            // see if we can resolve the indirect jump by assuming
            // one byte read is in bound [0,255]
            GraphPtr g = jtip.BuildAnalysisGraph(indexSlicer.visitedEdges);
	        BoundFactsCalculator bfc(func, g, func->entry() == block,  true, se);
	        bfc.CalculateBoundedFacts();
	    
	        StridedInterval target;
	        jtip.IsIndexBounded(g, bfc, target);
        }
        if (jtip.findBound) {
            parsing_printf(" find bound %s for %lx\n", jtip.bound.format().c_str(), block->last());
	        b = jtip.bound;
        } else {
            parsing_printf(" Cannot find bound, assume there are at most 256 entries and scan the table for indirect jump at %lx\n", block->last());
	        b = StridedInterval(1, 0, 255);
        }
    } else {
        b = StridedInterval(1, 0, 8);
    }
    std::vector<std::pair< Address, Dyninst::ParseAPI::EdgeTypeEnum > > jumpTableOutEdges;

    Function::JumpTableInstance inst;
    inst.jumpTargetExpr = jtfp.jumpTargetExpr;
    inst.memoryReadSize = GetMemoryReadSize(jtfp.memLoc);
    inst.isZeroExtend = IsZeroExtend(jtfp.memLoc);
    inst.block = block;
    auto readTable = [&](bool cutAtNextTable) {
        jumpTableOutEdges.clear();
        inst.tableStart = inst.tableEnd = 0;
        inst.indexStride = 0;
        inst.tableEntryMap.clear();
        ReadTable(jtfp.jumpTargetExpr,
                  jtfp.index,
                  b,
                  inst.memoryReadSize,
                  inst.isZeroExtend,
                  jtfp.constAddr,
                  jumpTableOutEdges,
                  inst.tableStart,
                  inst.tableEnd,
                  inst.indexStride,
                  inst.tableEntryMap,
                  cutAtNextTable);
    };
    readTable(!boundFromSlice);
    // A bound from the slice can be a wrong exact value: the slice takes a register the call
    // returns, or a stack slot a callee writes, across the call as unchanged (#2699, #2700).
    // A bound that reads no entry is wrong, so read the table as without a bound.  That read
    // has to end at the next table base: where no scan gives the bases it could run into the
    // next table, and the jump keeps its sink edge instead.
    if (boundFromSlice && !variableArguFormat && inst.tableEntryMap.empty() &&
        jumpTableBases(*block->obj()).hasScan()) {
        parsing_printf(" bound %s reads no entry, scan as without a bound\n", b.format().c_str());
        b = StridedInterval(1, 0, 255);
        readTable(true);
    }

    inst.tableEnd += inst.indexStride;
    if (jumpTableOutEdges.size() > 0 && inst.indexStride > 0) {
        // A jump can be analyzed more than once while its function is parsed: first without a
        // bound, then again once a bound is found.  finalize_jump_tables, which runs once after
        // the parse, removes the over-read edges through this record, so the record must hold the
        // entries from every analysis of the jump, not just the latest.
        auto& tables{func->getJumpTables()};
        auto old{tables.find(block->last())};
        if (old != tables.end()) {
            inst.tableEntryMap.insert(old->second.tableEntryMap.begin(), old->second.tableEntryMap.end());
            // The start stays that of the latest analysis: finalize_jump_tables also uses it as
            // the end of the table before this one, so a lower start from an analysis without a
            // bound would cut that table short.
            inst.tableEnd = std::max(inst.tableEnd, old->second.tableEnd);
        }
        tables[block->last()] = inst;
    }

    parsing_printf(", find %lu edges\n", jumpTableOutEdges.size());
    outEdges.insert(outEdges.end(), jumpTableOutEdges.begin(), jumpTableOutEdges.end());
    return !jumpTableOutEdges.empty();
}						       




// Find all blocks that reach the block containing the indirect jump
void IndirectControlFlowAnalyzer::GetAllReachableBlock() {
    reachable.clear();
    queue<Block*> q;
    q.push(block);
    while (!q.empty()) {
        ParseAPI::Block *cur = q.front();
	q.pop();
	if (reachable.find(cur) != reachable.end()) continue;
	reachable.insert(cur);
    boost::lock_guard<Block> g(*cur);
	for (auto eit = cur->sources().begin(); eit != cur->sources().end(); ++eit)
	    if ((*eit)->intraproc()) {
	        if ((*eit)->src() == NULL) {
		    fprintf(stderr, "edge type = %d, target block [%lx, %lx)\n", (*eit)->type(), cur->start(), cur->end());
		}
	        q.push((*eit)->src());
	    }
    }

}


static Address ThunkAdjustment(Address afterThunk, MachRegister reg, ParseAPI::Block *b) {
    // After the call to thunk, there is usually
    // an add insturction like ADD ebx, OFFSET to adjust
    // the value coming out of thunk.
   
    const unsigned char* buf = (const unsigned char*) (b->region()->getPtrToInstruction(afterThunk));
    InstructionDecoder dec(buf, b->end() - b->start(), b->obj()->cs()->getArch());
    Instruction nextInsn = dec.decode();
    // It has to be an add
    if (nextInsn.getOperation().getID() != e_add) return 0;
    auto operands = nextInsn.getAllOperands();
    RegisterAST::Ptr regAST = boost::dynamic_pointer_cast<RegisterAST>(operands[0].getValue());
    // The first operand should be a register
    if (regAST == 0) return 0;
    if (regAST->getID() != reg) return 0;
    Result res = operands[1].getValue()->eval();
    // A not defined result means that
    // the second operand is not an immediate
    if (!res.defined) return 0;
    return res.convert<Address>();
}

void IndirectControlFlowAnalyzer::FindAllThunks() {
    // Enumuerate every block to find thunk
    for (auto bit = reachable.begin(); bit != reachable.end(); ++bit) {
        // We intentional treat a getting PC call as a special case that does not
	// end a basic block. So, we need to check every instruction to find all thunks
        ParseAPI::Block *b = *bit;
	const unsigned char* buf =
            (const unsigned char*)(b->region()->getPtrToInstruction(b->start()));
	if( buf == NULL ) {
	    parsing_printf("%s[%d]: failed to get pointer to instruction by offset\n",FILE__, __LINE__);
	    return;
	}
	InstructionDecoder dec(buf, b->end() - b->start(), b->obj()->cs()->getArch());
	InsnAdapter::IA_IAPI* insnBlock = InsnAdapter::IA_IAPI::makePlatformIA_IAPI(b->obj()->cs()->getArch(), dec, b->start(), b->obj() , b->region(), b->obj()->cs(), b);
	Address cur = b->start();
	while (cur < b->end()) {
        if (insnBlock->getInstruction().isCall() && insnBlock->isThunk()) {
            bool valid;
            Address addr;
            boost::tie(valid, addr) = insnBlock->getCFT();
            const unsigned char *target = (const unsigned char *) b->region()->getPtrToInstruction(addr);
            // CFT may be located in another Region. In such case target will be 0, and we should find proper Region
            // TODO search for the correct Region instead of just ignoring the instruction
            if ( target )
            {
                InstructionDecoder targetChecker(target, InstructionDecoder::maxInstructionLength, b->obj()->cs()->getArch());
                Instruction thunkFirst = targetChecker.decode();
                set<RegisterAST::Ptr> thunkTargetRegs;
                thunkFirst.getWriteSet(thunkTargetRegs);

                for (auto curReg = thunkTargetRegs.begin(); curReg != thunkTargetRegs.end(); ++curReg) {
                    ThunkInfo t;
                    t.reg = (*curReg)->getID();
                    t.value = insnBlock->getAddr() + insnBlock->getInstruction().size();
                    t.value += ThunkAdjustment(t.value, t.reg, b);
                    t.block = b;
                    thunks.insert(make_pair(insnBlock->getAddr(), t));
                    parsing_printf("\tfind thunk at %lx, storing value %lx to %s\n", insnBlock->getAddr(), t.value , t.reg.name().c_str());
                }
            }
        }
	    cur += insnBlock->getInstruction().size();
	    if (cur < b->end()) insnBlock->advance();
	}
	delete insnBlock;
    }
}

void IndirectControlFlowAnalyzer::ReadTable(AST::Ptr jumpTargetExpr,
                                            AbsRegion index,
                                            StridedInterval &indexBound,
                                            int memoryReadSize,
                                            bool isZeroExtend,
                                            set<Address> &constAddr,
                                            std::vector<std::pair<Address, Dyninst::ParseAPI::EdgeTypeEnum> > &targetEdges,
                                            Address &minReadAddress,
                                            Address &maxReadAddress,
                                            int &indexStride,
                                            std::map<Address, Address>& entries,
                                            bool cutAtNextTable) {
    CodeSource *cs = block->obj()->cs();
    JumpTableBases const& tableBases{jumpTableBases(*block->obj())};
    set<Address> jumpTargets;
    Address prevReadAddress = 0;
    Address nextTable{Dyninst::ADDRESS_INVALID};
    auto start = std::max(indexBound.low,0L);
    for (auto v = start; v <= indexBound.high; v += indexBound.stride) {
        JumpTableReadVisitor jtrv(index, v, cs, block->region(), isZeroExtend, memoryReadSize);
        jumpTargetExpr->accept(&jtrv);
       if (jtrv.valid && cs->isCode(jtrv.targetAddress)) {
            if ((cs->getArch() == Arch_x86_64 || cs->getArch() == Arch_riscv64) && FindJunkInstruction(jtrv.targetAddress)) {
                parsing_printf("WARNING: resolving jump tables leads to junk instruction from %lx\n", jtrv.targetAddress);
                break;
            }
            // Without a bound the read can run into the table that follows this one, whose
            // entries are relative to its own base, so it ends before the next table base the
            // code loads (see JumpTableBases).  A bounded read is left alone: code can also
            // load an address inside a table (a base with the index offset folded in, or a
            // pointer used as data), and that must not cut a table whose extent is known.
            if (cutAtNextTable && prevReadAddress == 0) {
                nextTable = tableBases.next(jtrv.readAddress);
                // An index offset folded into the read (T[i-1] as -4(base,i,4)) starts the
                // read below the base the code loads, and the next base above the first read
                // is then this table's own.  For a table of offsets that base is the target
                // less the entry; search above it.
                Address const loadedBase{jtrv.targetAddress - static_cast<Address>(jtrv.readValue)};
                if (nextTable == loadedBase) {
                    nextTable = tableBases.next(loadedBase);
                }
            }
            if (nextTable != Dyninst::ADDRESS_INVALID && jtrv.readAddress >= nextTable) {
                parsing_printf("\t index %ld, table address %lx is the base of another table at %lx, stop\n", v, jtrv.readAddress, nextTable);
                break;
            }
            if (jtrv.readAddress < minReadAddress || minReadAddress == 0) minReadAddress = jtrv.readAddress;
            if (jtrv.readAddress > maxReadAddress) maxReadAddress = jtrv.readAddress;
            if (prevReadAddress > 0) indexStride = jtrv.readAddress - prevReadAddress;
            prevReadAddress = jtrv.readAddress;
            parsing_printf("\t index %ld, table address %lx, target address %lx\n", v, jtrv.readAddress, jtrv.targetAddress);
            jumpTargets.insert(jtrv.targetAddress);
            entries[jtrv.readAddress] = jtrv.targetAddress;
        } else {
            // We have a bad entry. We stop here, as we have wrong information
            // In this case, we keep the good entries
            parsing_printf("WARNING: resolving jump tables leads to a bad address %lx\n", jtrv.targetAddress);
            break;
        }
        if (indexBound.stride == 0) break;
    }
    for (auto ait = constAddr.begin(); ait != constAddr.end(); ++ait) {
        if (block->region()->isCode(*ait)) {
	    jumpTargets.insert(*ait);
	}
    }
    for (auto tit = jumpTargets.begin(); tit != jumpTargets.end(); ++tit) {
        targetEdges.push_back(make_pair(*tit, INDIRECT));
    }
}

int IndirectControlFlowAnalyzer::GetMemoryReadSize(Assignment::Ptr memLoc) {
    if (!memLoc) {
        parsing_printf("\tmemLoc is null\n");
        return 0;
    }
    Instruction i = memLoc->insn();
    auto ops = i.getAllOperands();
    parsing_printf("\t there are %lu operands\n", ops.size());
    for (auto oit = ops.begin(); oit != ops.end(); ++oit) {
        Operand o = *oit;
	if (o.readsMemory()) {
	    Expression::Ptr exp = o.getValue();
	    return exp->size();
	}
    }
    return 0;
}

bool IndirectControlFlowAnalyzer::IsZeroExtend(Assignment::Ptr memLoc) {
    if (!memLoc) {
        parsing_printf("\tmemLoc is null\n");
        return false;
    }
    Instruction i = memLoc->insn();
    parsing_printf("check zero extend %s\n", i.format().c_str());
    if (i.format().find("movz") != string::npos) return true;
    return false;
}

bool IndirectControlFlowAnalyzer::FindJunkInstruction(Address addr) {
    unsigned size = block->region()->offset() + block->region()->length() - addr; 
    const unsigned char* buffer = (const unsigned char *)(func->isrc()->getPtrToInstruction(addr));
    InstructionDecoder dec(buffer,size,block->region()->getArch());
    Dyninst::InsnAdapter::IA_IAPI* ahPtr = Dyninst::InsnAdapter::IA_IAPI::makePlatformIA_IAPI(func->obj()->cs()->getArch(), dec, addr, func->obj(), block->region(), func->isrc(), NULL);

    while (!ahPtr->hasCFT()) {
        Instruction i = ahPtr->current_instruction();
        if (!i.isValid()) {
            return true;
        }
        if (i.size() == 2 && i.rawByte(0) == 0x00 && i.rawByte(1) == 0x00) {
            return true;
        }
        ahPtr->advance();
    }
    delete ahPtr;
    return false;
}
