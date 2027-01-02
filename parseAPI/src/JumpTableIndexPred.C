#include "dyntypes.h"
#include "Node.h"
#include "Graph.h"

#include "debug_parse.h"
#include "CodeObject.h"
#include "JumpTableIndexPred.h"
#include "IndirectASTVisitor.h"

#include "Instruction.h"
#include "InstructionDecoder.h"

#include "AbslocInterface.h"
#include "SymEval.h"

#include <algorithm>
#include <vector>

using namespace Dyninst;
using namespace Dyninst::DataflowAPI;
using namespace Dyninst::ParseAPI;
using namespace Dyninst::InstructionAPI;
// Assume the table contain less than this many entries.
#define MAX_TABLE_ENTRY 1000000


using SliceNodeMap = map<ParseAPI::Block*, map<AssignmentPtr, SliceNode::Ptr> >;

// The address of the next slice node after srcNode in curBlock, or 0 if there is none.
// In srcNode's own block, only nodes at larger addresses come after it.
static Address NextSliceNodeAddr(SliceNode::Ptr srcNode,
                                 ParseAPI::Block* curBlock,
                                 const SliceNodeMap &targetMap) {
    auto const candNodes{targetMap.find(curBlock)};
    if (candNodes == targetMap.end()) return 0;
    Address addr{0};
    for (auto const &cand : candNodes->second)
	// The node has to be either in a different block from the source node
	// or in the same block but has a larger address to be considered 
	// reachable from the source node
	if (cand.first->addr() > srcNode->addr() || curBlock != srcNode->block())
	    if (addr == 0 || addr > cand.first->addr()) {
		addr = cand.first->addr();
	    }
    return addr;
}

static bool IsWalkedEdge(ParseAPI::Edge *e, const set<ParseAPI::Edge*> &allowedEdges) {
    // Xiaozhu:
    // Our current slicing code ignores tail calls 
    // (the slice code only checks if an edge type is CALL or not)
    // so, I should be consistent here.
    // If the slice code considers tail calls, need to change
    // the predicate to e->interproc()
    return !e->isCall() && 
           !e->isReturn() && 
	   !e->isCatch() && 
	   !e->interproc() && 
	   allowedEdges.find(e) != allowedEdges.end();
}

static void BuildEdgesAux(SliceNode::Ptr srcNode,
                          ParseAPI::Block* curBlock,
			  const SliceNodeMap &targetMap,
			  GraphPtr newG,
			  set<ParseAPI::Block*> &visit,
			  EdgeTypeEnum t,
			  const set<ParseAPI::Edge*> &allowedEdges,
			  const set<SliceNode::Ptr> &afterCall) {
    Address const addr{NextSliceNodeAddr(srcNode, curBlock, targetMap)};
    if (addr != 0) {
	// There may be several assignments locating 
	// at the same address. Need to connecting all.
	if (t == _edgetype_end_) t = FALLTHROUGH;
	for (auto const &cand : targetMap.at(curBlock))
	    if (addr == cand.first->addr()) {
		bool const crossesCall{afterCall.find(cand.second) != afterCall.end()};
		newG->insertPair(srcNode, cand.second, TypedSliceEdge::create(srcNode, cand.second, t, crossesCall));
	    }
	return;
    }

    if (visit.find(curBlock) != visit.end()) return;
    visit.insert(curBlock);
    // The walk visits each block once, so a block reached along several successors is
    // connected only through the first one taken, and that edge's type decides which
    // branch condition bounds the index.  Block::edgelist is ordered by Edge pointer;
    // walking the successors by target address and edge type keeps the analysis graph,
    // and with it the bound, independent of the heap layout.
    Block::edgelist targetSet;
    curBlock->copy_targets(targetSet);
    std::vector<ParseAPI::Edge*> targets(targetSet.begin(), targetSet.end());
    std::sort(targets.begin(), targets.end(), [](const ParseAPI::Edge* a, const ParseAPI::Edge* b) {
        if (a->trg()->start() != b->trg()->start())
            return a->trg()->start() < b->trg()->start();
        return a->type() < b->type();
    });
    for (auto eit = targets.begin(); eit != targets.end(); ++eit) {
        if (IsWalkedEdge(*eit, allowedEdges)) {
	    EdgeTypeEnum newT = t; 
	    if (t == _edgetype_end_) {
	        if ((*eit)->isConditional() && ((*eit)->isBranch() || (*eit)->isFallthrough())) 
		    newT = (*eit)->type();
		else 
		    newT = FALLTHROUGH;
	    } 
	    BuildEdgesAux(srcNode, (*eit)->trg(), targetMap, newG, visit, newT, allowedEdges, afterCall);
	}
    }
}			  

// Collects in afterCall the slice nodes that srcNode reaches along a path that crosses a
// call's fall-through edge.  BuildEdgesAux visits each block once, so the path it connects
// two nodes through need not be the one with the call; this walk visits a block once with
// and once without a call behind it, so that any path with a call counts.
static void FindNodesAfterCall(SliceNode::Ptr srcNode,
                               ParseAPI::Block* curBlock,
			       bool crossedCall,
			       const SliceNodeMap &targetMap,
			       set<pair<ParseAPI::Block*, bool> > &visit,
			       const set<ParseAPI::Edge*> &allowedEdges,
			       set<SliceNode::Ptr> &afterCall) {
    Address const addr{NextSliceNodeAddr(srcNode, curBlock, targetMap)};
    if (addr != 0) {
	if (crossedCall)
	    for (auto const &cand : targetMap.at(curBlock))
		if (addr == cand.first->addr()) afterCall.insert(cand.second);
	return;
    }

    if (!visit.insert({curBlock, crossedCall}).second) return;
    Block::edgelist targets;
    curBlock->copy_targets(targets);
    for (ParseAPI::Edge *e : targets)
        if (IsWalkedEdge(e, allowedEdges))
	    FindNodesAfterCall(srcNode, e->trg(), crossedCall || e->isCallFallthrough(),
	                       targetMap, visit, allowedEdges, afterCall);
}

static void BuildEdges(SliceNode::Ptr curNode,
		       const SliceNodeMap &targetMap,
		       GraphPtr newG,
		       const set<ParseAPI::Edge*> &allowedEdges,
		       bool sliceCrossesCall) {
    set<SliceNode::Ptr> afterCall;
    if (sliceCrossesCall) {
        set<pair<ParseAPI::Block*, bool> > callVisit;
	FindNodesAfterCall(curNode, curNode->block(), false, targetMap, callVisit, allowedEdges, afterCall);
    }
    set<ParseAPI::Block*> visit;		     
    BuildEdgesAux(curNode, curNode->block(), targetMap, newG, visit, _edgetype_end_, allowedEdges, afterCall);
}		       

static bool AssignIsZF(Assignment::Ptr a) {
    return a->out().absloc().type() == Absloc::Register &&
	   a->out().absloc().reg().isZeroFlag();
}

// Whether the assignment writes memory. An xchg with a memory operand writes
// memory, but its assignment to the register operand does not: it reads the
// memory operand, like a load.
static bool WritesMemory(Assignment::Ptr a) {
    if (!a->insn().writesMemory()) return false;
    return a->insn().getOperation().getID() != e_xchg ||
           a->out().absloc().type() != Absloc::Register;
}

static bool IsPushAndChangeSP(Assignment::Ptr a) {
    entryID id = a->insn().getOperation().getID();
    if (id != e_push) return false;
    Absloc aloc = a->out().absloc();
    if (aloc.type() == Absloc::Register && aloc.reg().isStackPointer()) return true;
    return false;;

}

GraphPtr JumpTableIndexPred::BuildAnalysisGraph(set<ParseAPI::Edge*> &visitedEdges) {
    GraphPtr newG = Graph::createGraph();
    
    NodeIterator gbegin, gend;
    parsing_printf("\t\t start to build analysis graph\n");

    // Create a map to help find whether we have reached a node
    SliceNodeMap targetMap;

    // Assignments that are at these addresses have flag assignment colocated
    set<Address> shouldSkip;
    for (auto ait = currentAssigns.begin(); ait != currentAssigns.end(); ++ait) {
	if (AssignIsZF(*ait))
	    shouldSkip.insert((*ait)->addr());
    }
    parsing_printf("\t\t calculate skipped nodes\n");

    // Whether an assignment of the slice becomes a node of the graph
    auto analyzed = [&](Assignment::Ptr a) {
        return (AssignIsZF(a) || shouldSkip.find(a->addr()) == shouldSkip.end())
            && !IsPushAndChangeSP(a)
            && (!WritesMemory(a) || MatchReadAST(a));
    };

    // An xchg has one assignment per operand, and the transfer function of
    // either one (BoundFact::SwapFact) exchanges the facts of both operands,
    // so the graph takes only one of them. Choose among those that become a
    // node: an assignment dropped by the filter above cannot stand in for the
    // xchg. When both qualify, take the one with the smaller output region;
    // currentAssigns is ordered by pointer.
    map<Address, Assignment::Ptr> xchgByAddr;
    for (auto ait = currentAssigns.begin(); ait != currentAssigns.end(); ++ait) {
        if ((*ait)->insn().getOperation().getID() == e_xchg && analyzed(*ait)) {
	    auto x = xchgByAddr.find((*ait)->addr());
	    if (x == xchgByAddr.end() || (*ait)->out() < x->second->out())
	        xchgByAddr[(*ait)->addr()] = *ait;
	}
    }
    parsing_printf("\t\t calculate xchg assignments\n");
   
    for (auto ait = currentAssigns.begin(); ait != currentAssigns.end(); ++ait) {
        Assignment::Ptr a = *ait;
	if (!analyzed(a)) continue;
	if (a->insn().getOperation().getID() == e_xchg && xchgByAddr[a->addr()] != a) continue;
	SliceNode::Ptr newNode = SliceNode::create(a, a->block(), a->func());
	targetMap[a->block()][a] = newNode;
	newG->addNode(newNode);
    }
    parsing_printf("\t\t calculate nodes in the new graph\n");
    bool const sliceCrossesCall{std::any_of(visitedEdges.begin(), visitedEdges.end(),
                                            [](const ParseAPI::Edge *e) { return e->isCallFallthrough(); })};
    // Start from each node to do DFS and build edges
    newG->allNodes(gbegin, gend);
    for (; gbegin != gend; ++gbegin) {
        SliceNode::Ptr node = boost::static_pointer_cast<SliceNode>(*gbegin);
	BuildEdges(node, targetMap, newG, visitedEdges, sliceCrossesCall);
    }
    parsing_printf("\t\t calculate edges in the new graph\n");
/*
    // Build a virtual exit node
    SliceNode::Ptr virtualExit = SliceNode::create(Assignment::Ptr(), NULL, NULL);
    newG->addNode(virtualExit);
    newG->allNodes(gbegin, gend);
    for (; gbegin != gend; ++gbegin) {
        SliceNode::Ptr cur = boost::static_pointer_cast<SliceNode>(*gbegin);
	if (!cur->hasOutEdges() && cur != virtualExit) {
	    newG->insertPair(cur, virtualExit, TypedSliceEdge::create(cur, virtualExit, FALLTHROUGH));
	}
    }
    parsing_printf("\t\t calculate virtual nodes in the new graph\n");
*/
    newG->adjustEntryAndExitNodes();

    return newG;

}


bool JumpTableIndexPred::addNodeCallback(AssignmentPtr ap, set<ParseAPI::Edge*> &visitedEdges) {
    if (unknownInstruction) return false;
    if (currentAssigns.find(ap) != currentAssigns.end()) return true;
    // For flags, we only analyze zf. Filter them before the size limit:
    // an assignment that would be ignored anyway must not end the slice.
    if (ap->out().absloc().type() == Absloc::Register) {
        MachRegister reg = ap->out().absloc().reg();
	if (reg.isFlag() && !reg.isZeroFlag()) {
	    return true;
	}
    }
    if (currentAssigns.size() > 50) return false;
    pair<AST::Ptr, bool> expandRet = se.ExpandAssignment(ap);

    currentAssigns.insert(ap);

    parsing_printf("Adding assignment %s in instruction %s at %lx, total %lu\n", ap->format().c_str(), ap->insn().format().c_str(), ap->addr(), currentAssigns.size());
/*
    if (ap->insn() && ap->insn().readsMemory() && firstMemoryRead) {
        firstMemoryRead = false;
	parsing_printf("\tThe first memory read, check if format is correct\n");
	if 
    }
*/

    if (!expandRet.second || expandRet.first == NULL) {
        if (ap && ap->block() && ap->block()->obj()->cs()->getArch() == Arch_aarch64) {
            unknownInstruction = true;
        }
        parsing_printf("\t add unknown instruction, opcode %u, %d\n", ap->insn().getOperation().getID(), ap->insn().getOperation().getID() == aarch64_op_b_cond); 
        return true;
    }

    // If this assignment writes memory,
    // we only want to analyze it when it writes to 
    // an AST we have seen before and potentially
    // can used for aliasing
    if (WritesMemory(ap)) {
        if (!MatchReadAST(ap)) return true;
    }

    // If this assignment reads memory,
    // we record the AST of the read so
    // that in the future we can match a
    // corresponding write to identify aliasing
    if (ap->insn().readsMemory() && expandRet.first->getID() == AST::V_RoseAST) {
        RoseAST::Ptr roseAST = boost::static_pointer_cast<RoseAST>(expandRet.first);
	if (roseAST->val().op == ROSEOperation::derefOp) {
	    readAST.push_back(expandRet.first);
	}
    }
    // I really do not want to redo the analysis from scratch,
    // but it seems like with newly added edges and nodes,
    // it is necessary to redo.

    // We create the CFG based on the found nodes
    GraphPtr g = BuildAnalysisGraph(visitedEdges);
    BoundFactsCalculator bfc(func, g, func->entry() == block, false, se);
    bfc.CalculateBoundedFacts();

    StridedInterval target;
    bool ijt = IsIndexBounded(g, bfc, target);
    if (ijt) {
	// Now we have stopped slicing, so the cache contents may not be complete any more.
	setClearCache(true);
        return false;
    } else {
        return true;
    }	



}

bool JumpTableIndexPred::IsIndexBounded(GraphPtr slice,
                                       BoundFactsCalculator &bfc,
                                       StridedInterval &target) {
    findBound = false;
    NodeIterator exitBegin, exitEnd, srcBegin, srcEnd;
    slice->exitNodes(exitBegin, exitEnd);
    if (exitBegin == exitEnd) {
        parsing_printf("WARNING: Do not find exit node for analyzing indirect jump at %lx ....\n", block->last());
	return false;
    }
    SliceNode::Ptr virtualExit = boost::static_pointer_cast<SliceNode>(*exitBegin);
    virtualExit->ins(srcBegin, srcEnd);
    SliceNode::Ptr jumpNode = boost::static_pointer_cast<SliceNode>(*srcBegin);
    
    BoundFact *bf = bfc.GetBoundFactOut(virtualExit);
    VariableAST::Ptr i = VariableAST::create(Variable(index));
    StridedInterval *tarBoundValue = bf->GetBound(i);
    parsing_printf("\t checking index bound for %s, %s", index.format().c_str(), tarBoundValue ? "found bound" : "no bound");
    if (tarBoundValue != NULL) {
        target = *(tarBoundValue);
	uint64_t s = target.size();
	if (s > 0 && s <= MAX_TABLE_ENTRY) {
	    findBound = true;
	    bound = target;
	    return true;
	}
    }
    return false;
}

bool JumpTableIndexPred::MatchReadAST(Assignment::Ptr a) {
    pair<AST::Ptr, bool> expandRet = se.ExpandAssignment(a);
    if (!expandRet.second || expandRet.first == NULL) return false;
    if (a->out().generator() == NULL) return false;
    AST::Ptr write = se.SimplifyAnAST(RoseAST::create(ROSEOperation(ROSEOperation::derefOp, a->out().size()), a->out().generator()), 
                                   SymbolicExpression::PCValue(a->addr(),
				           a->insn().size(),
					   a->block()->obj()->cs()->getArch()));

    if (write == NULL) return false;
    for (auto ait = readAST.begin(); ait != readAST.end(); ++ait) 
        if (*write == **ait) return true;
    return false;
}

bool JumpTableIndexPred::modifyCurrentFrame(Slicer::SliceFrame &frame, Graph::Ptr g, Slicer *) {
    parsing_printf("\tIn JumpTableIndexPred::modifyCurrentFrame, size %u\n", g->size());

    if (g->size() == 1) {
        /* This is the start of the jump table index slice.
	 * As the slicing interface only works with an assignment, 
	 * we wants to only keep the index AbsRegion in the current active map
	 */
	Slicer::SliceFrame::ActiveMap::iterator it1, it2;
	it1 = frame.active.begin();
	while (it1 != frame.active.end()) {
	    parsing_printf("\t\tactive region %s\n", it1->first.format().c_str());
	    if (it1->first != index) {
	        it2 = it1;
		++it2;
		frame.active.erase(it1);
		it1 = it2;
	    } else {
	        it1++;
	    }
	}
    }
    return true;
}

bool JumpTableIndexPred::ignoreEdge(ParseAPI::Edge *e) {
    // Assume that jump tables are independent
    if (e->isBranch() && e->isIndirect()) return true;
    return false;
}
