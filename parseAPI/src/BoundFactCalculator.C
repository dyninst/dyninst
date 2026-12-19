#include "dyntypes.h"
#include "CodeObject.h"
#include "CodeSource.h"
#include "BoundFactCalculator.h"
#include "IndirectASTVisitor.h"
#include "debug_parse.h"
#include "Instruction.h"
#include "JumpTableIndexPred.h"
#include "registers/x86_64_regs.h"

#include <algorithm>
using namespace Dyninst::InstructionAPI;

// The order in which the nodes of an SCC are visited: by address, then by
// the location an assignment writes. The virtual entry and exit nodes have
// no assignment and come first at their address.
static bool SliceNodeOrder(const Node::Ptr &a, const Node::Ptr &b) {
    SliceNode::Ptr x = boost::static_pointer_cast<SliceNode>(a);
    SliceNode::Ptr y = boost::static_pointer_cast<SliceNode>(b);
    if (x->addr() != y->addr()) return x->addr() < y->addr();
    if (!x->assign() || !y->assign()) return !x->assign() && y->assign();
    return x->assign()->out() < y->assign()->out();
}

void BoundFactsCalculator::NaturalDFS(Node::Ptr cur) {
    nodeColor[cur] = 1;
    NodeIterator nbegin, nend;
    cur->outs(nbegin, nend);

    for (; nbegin != nend; ++nbegin)
        if (nodeColor.find(*nbegin) == nodeColor.end())
	    NaturalDFS(*nbegin);

    reverseOrder.push_back(cur);

}

void BoundFactsCalculator::ReverseDFS(Node::Ptr cur) {
    nodeColor[cur] = 1;
    analysisOrder[cur] = orderStamp;
    NodeIterator nbegin, nend;
    cur->ins(nbegin, nend);

    for (; nbegin != nend; ++nbegin)
        if (nodeColor.find(*nbegin) == nodeColor.end())
	    ReverseDFS(*nbegin);
}

static void BuildEdgeFromVirtualEntry(SliceNode::Ptr virtualEntry,
                                      ParseAPI::Block *curBlock,
				      map<ParseAPI::Block*, vector<SliceNode::Ptr> >&targetMap,
				      set<ParseAPI::Block*> &visit,
				      GraphPtr slice) {
    if (targetMap.find(curBlock) != targetMap.end()) {
        const vector<SliceNode::Ptr> &targets = targetMap[curBlock];
	for (auto nit = targets.begin(); nit != targets.end(); ++nit) {
	    SliceNode::Ptr trgNode = *nit;
	    slice->insertPair(virtualEntry, trgNode, TypedSliceEdge::create(virtualEntry, trgNode, FALLTHROUGH));
	}
	return;
    }
    if (visit.find(curBlock) != visit.end()) return;
    visit.insert(curBlock);
    Block::edgelist targets;
    curBlock->copy_targets(targets);
    for (auto eit = targets.begin(); eit != targets.end(); ++eit)
        if (!(*eit)->isCall() && !(*eit)->isReturn() && !(*eit)->isCatch() && !(*eit)->interproc()) {
	    BuildEdgeFromVirtualEntry(virtualEntry, (*eit)->trg(), targetMap, visit, slice);
	}
}

void BoundFactsCalculator::DetermineAnalysisOrder() {
    NodeIterator nbegin, nend;
    slice->allNodes(nbegin, nend);

    nodeColor.clear();
    reverseOrder.clear();
    analysisOrder.clear();
    for (; nbegin != nend; ++nbegin)
        if (nodeColor.find(*nbegin) == nodeColor.end()) {
	    NaturalDFS(*nbegin);
	}
    nodeColor.clear();
    orderStamp = 0;
    for (auto nit = reverseOrder.rbegin(); nit != reverseOrder.rend(); ++nit)
        if (nodeColor.find(*nit) == nodeColor.end()) {
	    ++orderStamp;
	    ReverseDFS(*nit);
	}

    // Create a virtual entry node that has
    // edges into all entry SCCs
    SliceNode::Ptr virtualEntry = SliceNode::create(Assignment::Ptr(), func->entry(), func);
    analysisOrder[virtualEntry] = 0;
    for (int curOrder = 1; curOrder <= orderStamp; ++curOrder) {
        // First determine all nodes in this SCC
        vector<Node::Ptr> curNodes;
	slice->allNodes(nbegin, nend);
	for (; nbegin != nend; ++nbegin) {
	    if (analysisOrder[*nbegin] == curOrder) {
	        curNodes.push_back(*nbegin);
	    }
	}

        // If this SCC does not have any outside edge,
	// it is an entry SCC and we need to connect
	// the virtual entry to it
	if (!HasIncomingEdgesFromLowerLevel(curOrder, curNodes)) {
	    if (curNodes.size() == 1) {
	        // If the SCC has only one node,
		// we connect the virtual entry to this single node
	        SliceNode::Ptr node = boost::static_pointer_cast<SliceNode>(*(curNodes.begin()));
	        slice->insertPair(virtualEntry, node, TypedSliceEdge::create(virtualEntry, node, FALLTHROUGH));
	    } else {
	        // If there are more than one node in this SCC,
		// we do a DFS to see which nodes in the SCC can be
		// reached from the entry of the function without passing
		// through other nodes in the SCC.
		// Basically, we only connect edges from the virtual entry
		// to the entries of the SCC
	        set<ParseAPI::Block*> visit;
		map<ParseAPI::Block*, vector<SliceNode::Ptr> >targetMap;
		for (auto nit = curNodes.begin(); nit != curNodes.end(); ++nit) {
		    SliceNode::Ptr node = boost::static_pointer_cast<SliceNode>(*nit);
		    ParseAPI::Block * b = node->block();
		    Address addr = node->addr();
		    if (targetMap.find(b) == targetMap.end()) {
		        targetMap[b].push_back(node);
		    } else if (targetMap[b][0]->addr() > addr) {
		        targetMap[b].clear();
			targetMap[b].push_back(node);
		    } else if (targetMap[b][0]->addr() == addr) {
		        targetMap[b].push_back(node);
		    }
		}
		BuildEdgeFromVirtualEntry(virtualEntry, virtualEntry->block(), targetMap, visit, slice);
	    }
	}
    }
    slice->clearEntryNodes();
    slice->markAsEntryNode(virtualEntry);
}

bool BoundFactsCalculator::HasIncomingEdgesFromLowerLevel(int curOrder, vector<Node::Ptr>& curNodes) {
    for (auto nit = curNodes.begin(); nit != curNodes.end(); ++nit) {
        Node::Ptr cur = *nit;
	NodeIterator nbegin, nend;
	cur->ins(nbegin, nend);
	for (; nbegin != nend; ++nbegin)
	    if (analysisOrder[*nbegin] < curOrder) return true;
    }
    return false;

}

bool BoundFactsCalculator::CalculateBoundedFacts() {
    /* We use a dataflow analysis to calculate the value bound
     * of each register and potentially some memory locations.
     * The key steps of the dataflow analysis are 
     * 1. Determine the analysis order:
     *    First calculate all strongly connected components (SCC)
     *    of the graph. The flow analysis inside a SCC is 
     *    iterative. The flow analysis between several SCCs
     *    is done topologically. 
     * 2. For each node, need to calculate the meet and 
     *    calculate the transfer function.
     * 1. The meet should be simply an intersection of all the bounded facts 
     * along all paths. 
     * 2. To calculate the transfer function, we first get the symbolic expression
     * of the instrution for the node. Then depending on the instruction operation
     * and the meet result, we know what are still bounded. For example, loading 
     * memory is always unbounded; doing and operation on a register with a constant
     * makes the register bounded. 
     */

    DetermineAnalysisOrder();
    CollectComparedConstants();
    queue<Node::Ptr> workingList;
    unordered_set<Node::Ptr, Node::NodePtrHasher> inQueue;
    unordered_map<Node::Ptr, int, Node::NodePtrHasher> inQueueLimit;
    unordered_map<Node::Ptr, int, Node::NodePtrHasher> changes;
    // An SCC is first iterated without widening, so that a fixpoint the
    // iteration reaches within the visit limit is found exactly. Only if
    // the limit stops it is the SCC iterated again, with widening.
    bool widen = false;

    for (int curOrder = 0; curOrder <= orderStamp; ++curOrder) {
        // We first determine which nodes are
	// in this SCC
        vector<Node::Ptr> curNodes;
	NodeIterator nbegin, nend;
	slice->allNodes(nbegin, nend);
	for (; nbegin != nend; ++nbegin) {
	    if (analysisOrder[*nbegin] == curOrder) {
	        curNodes.push_back(*nbegin);
	    }
	}
	// The slice keeps its nodes in a hash set ordered by pointer;
	// visit them in address order so that the result does not
	// depend on where the nodes were allocated
	std::sort(curNodes.begin(), curNodes.end(), SliceNodeOrder);
	for (const auto &n : curNodes) {
	    workingList.push(n);
	    inQueue.insert(n);
	}
	bool stillChanging = false;

	if (!HasIncomingEdgesFromLowerLevel(curOrder, curNodes) && !curNodes.empty()) {
	    // If this SCC is an entry SCC,
	    // we choose a node inside the SCC
	    // and let it be top.
	    // This should only contain the virtual entry node
	    parsing_printf("This SCC does not incoming edges from outside\n");
	    boundFactsIn[curNodes[0]] = new BoundFact();
	    boundFactsOut[curNodes[0]] = new BoundFact();
	}
	parsing_printf("Starting analysis inside SCC %d\n", curOrder);
	// We now start iterative analysis inside the SCC
	while (!workingList.empty()) {
	    // We get the current node
	    Node::Ptr curNode = workingList.front();
	    workingList.pop();
	    inQueue.erase(curNode);

	    SliceNode::Ptr node = boost::static_pointer_cast<SliceNode>(curNode);
	    ++inQueueLimit[curNode];
	    BoundFact* oldFactIn = GetBoundFactIn(curNode);
	    bool allPredsCalculated{false};
	    if (inQueueLimit[curNode] > IN_QUEUE_LIMIT) {
	        // The node is not calculated again. If its facts do not
	        // cover what its predecessors give now, the facts of this
	        // SCC are not a fixpoint and cannot be used as bounds.
	        if (!stillChanging) {
	            BoundFact* newFactIn = Meet(curNode, allPredsCalculated);
	            if (newFactIn != NULL && oldFactIn != NULL) newFactIn->Meet(*oldFactIn);
	            if (newFactIn != NULL && (oldFactIn == NULL || *oldFactIn != *newFactIn)) {
	                parsing_printf("Bound facts at %lx still change after %d visits, drop the facts of SCC %d\n",
	                               node->addr(), IN_QUEUE_LIMIT, curOrder);
	                stillChanging = true;
	            }
	            if (newFactIn != NULL) delete newFactIn;
	        }
	        continue;
	    }

	    parsing_printf("Calculate Meet for %lx", node->addr());
	    if (node->assign()) {
	        parsing_printf(", insn: %s, assignment %s\n", node->assign()->insn().format().c_str(), node->assign()->format().c_str());
	    }
	    else {
	        if (node->block() == NULL)
		    parsing_printf(", the VirtualExit node\n");
		else
		    parsing_printf(", the VirtualEntry node\n");

	    }
	    parsing_printf("\tOld fact for %lx:\n", node->addr());
	    if (oldFactIn == NULL) parsing_printf("\t\t do not exist\n"); else oldFactIn->Print();

	    // We find all predecessors of the current node
	    // and calculates the union of the analysis results
	    // from the predecessors
	    BoundFact* newFactIn = Meet(curNode, allPredsCalculated);
	    parsing_printf("\tNew fact at %lx\n", node->addr());
	    if (newFactIn != NULL) newFactIn->Print(); else parsing_printf("\t\tNot calculated\n");

	    // If the current node has not been calcualted yet,
	    // or the new meet results are different from the
	    // old ones, we keep the new results
	    bool changed = newFactIn != NULL && (oldFactIn == NULL || *oldFactIn != *newFactIn);
	    // A fact that keeps growing around a loop is widened,
	    // so that the iteration ends without the visit limit
	    if (widen && changed && oldFactIn != NULL && allPredsCalculated &&
	        ++changes[curNode] >= WIDEN_AFTER_CHANGES) {
	        newFactIn->Meet(*oldFactIn);
	        Widen(*oldFactIn, *newFactIn);
	        parsing_printf("\tWidened fact at %lx\n", node->addr());
	        newFactIn->Print();
	        changed = *oldFactIn != *newFactIn;
	    }
	    if (changed) {
	        parsing_printf("\tFacts change!\n");
		if (oldFactIn != NULL) delete oldFactIn;
		boundFactsIn[curNode] = newFactIn;
		BoundFact* newFactOut = new BoundFact(*newFactIn);

		// The current node has a transfer function
		// that changes the analysis results
		if (!slice->isExitNode(curNode))
		    CalcTransferFunction(curNode, newFactOut);

		if (boundFactsOut.find(curNode) != boundFactsOut.end() && boundFactsOut[curNode] != NULL)
		    delete boundFactsOut[curNode];
		boundFactsOut[curNode] = newFactOut;
		vector<Node::Ptr> succs;
		curNode->outs(nbegin, nend);
	        for (; nbegin != nend; ++nbegin)
		    // We only add node inside current SCC into the working list
		    if (inQueue.find(*nbegin) == inQueue.end() && analysisOrder[*nbegin] == curOrder)
		        succs.push_back(*nbegin);
		std::sort(succs.begin(), succs.end(), SliceNodeOrder);
		for (const auto &succ : succs) {
		    workingList.push(succ);
		    inQueue.insert(succ);
		}
	    } else {
	        if (newFactIn != NULL) delete newFactIn;
		parsing_printf("\tFacts do not change!\n");
	    }

        }
	if (stillChanging && !widen) {
	    parsing_printf("Analyze SCC %d again with widening\n", curOrder);
	    for (const auto &n : curNodes) {
	        inQueueLimit.erase(n);
	        changes.erase(n);
	    }
	    ClearFacts(curNodes);
	    widen = true;
	    --curOrder;
	    continue;
	}
	widen = false;
	if (stillChanging) SetSCCToUnknown(curNodes);
    }

    return true;
}

static bool IsConditionalJump(Instruction insn) {
    entryID id = insn.getOperation().getID();
    if (id == e_je || id == e_jne ||
        id == e_jb || id == e_jae ||
	id == e_jbe || id == e_ja ||
	id == e_jb_jnaej_j || id == e_jnb_jae_j ||
	id == e_jle || id == e_jl ||
	id == e_jge || id == e_jg) return true;
    if (id == aarch64_op_b_cond) return true;
    if (id == power_op_bc || id == power_op_bcctr || id == power_op_bclr) return true;
    if (insn.getArch() == Arch_riscv64) {
        return insn.isBranch() && insn.isConditional();
    }
    return false;
}

BoundFact* BoundFactsCalculator::Meet(Node::Ptr curNode, bool &allPredsCalculated) {

    SliceNode::Ptr node = boost::static_pointer_cast<SliceNode>(curNode);

    EdgeIterator gbegin, gend;
    curNode->ins(gbegin, gend);
    vector<TypedSliceEdge::Ptr> inEdges;
    for (; gbegin != gend; ++gbegin)
        inEdges.push_back(boost::static_pointer_cast<TypedSliceEdge>(*gbegin));
    std::sort(inEdges.begin(), inEdges.end(),
              [](const TypedSliceEdge::Ptr &a, const TypedSliceEdge::Ptr &b) {
                  if (SliceNodeOrder(a->source(), b->source())) return true;
                  if (SliceNodeOrder(b->source(), a->source())) return false;
                  return a->type() < b->type();
              });
    BoundFact* newFact = NULL;
    allPredsCalculated = true;

    bool first = true;
    for (const auto &edge : inEdges) {
	SliceNode::Ptr srcNode = boost::static_pointer_cast<SliceNode>(edge->source());
	BoundFact *prevFact = GetBoundFactOut(srcNode);
	bool newCopy = false;
	if (prevFact == NULL) {
	    parsing_printf("\t\tIncoming node %lx has not been calculated yet, ignore it\n", srcNode->addr());
	    allPredsCalculated = false;
	    continue;
	} else {
	    // Otherwise, create a new copy.
	    // We do not want to overwrite the bound fact
	    // of the predecessor
	    prevFact = new BoundFact(*prevFact);
		newCopy = true;
	}
	parsing_printf("\t\tMeet incoming edge from %lx\n", srcNode->addr());
	parsing_printf("\t\tThe fact from %lx before applying transfer function\n", srcNode->addr());
	prevFact->Print();
	if (!srcNode->assign()) {
	    parsing_printf("\t\tThe predecessor node is the virtual entry ndoe\n");
	    if (firstBlock && handleOneByteRead) {
	        // If the indirect jump is in the entry block
	        // of the function, we assume that rax is in
	        // range [0,8] for analyzing the movaps table.
	        // NEED TO HAVE A SAFE WAY TO DO THIS!!
	        parsing_printf("\t\tApplying entry block rax assumption!\n");
	        AST::Ptr axAST;
	        if (func->entry()->obj()->cs()->getAddressWidth() == 8)
	            axAST = VariableAST::create(Variable(AbsRegion(Absloc(x86_64::rax))));
	        else
	            // DOES THIS REALLY SHOW UP IN 32-BIT CODE???
	            axAST = VariableAST::create(Variable(AbsRegion(Absloc(x86::eax))));
	        prevFact->GenFact(axAST, new StridedInterval(1,0,8), false);
	    }
	} else if (srcNode->assign() && IsConditionalJump(srcNode->assign()->insn())) {
	    // If the predecessor is a conditional jump,
	    // we can determine bound fact based on the predicate and the edge type
  	    parsing_printf("\t\tThe predecessor node is a conditional jump!\n");
	    if (!prevFact->ConditionalJumpBound(srcNode->assign()->insn(), edge->type())) {
	        parsing_printf("From %lx to %lx\n", srcNode->addr(), node->addr());
	    }
	}
	// After the branch condition: it holds at the branch, before the call.
	if (edge->crossesCall()) {
	    Architecture const arch{func->obj()->cs()->getArch()};
	    if (BoundFact::KnowsCallPreservedRegisters(arch)) {
	        parsing_printf("\t\tA call lies between %lx and %lx, forget the registers it may overwrite\n", srcNode->addr(), node->addr());
	        prevFact->KillCallClobbered(arch);
	    } else {
	        parsing_printf("\t\tA call lies between %lx and %lx, but the ABI names no register this architecture preserves across a call; keep the facts\n", srcNode->addr(), node->addr());
	    }
	}

	parsing_printf("\t\tFact from %lx after applying transfer function\n", srcNode->addr());
	prevFact->Print();
        if (first) {
	    // For the first incoming dataflow fact,
	    // we just copy it.
	    // We can do this because if an a-loc
	    // is missing in the fact map, we assume
	    // the a-loc is top.
	    first = false;
	    if (newCopy) newFact = prevFact; else newFact = new BoundFact(*prevFact);
	} else {
	    newFact->Meet(*prevFact);
	    if (newCopy) delete prevFact;
        }
    }
    return newFact;
}

void BoundFactsCalculator::CalcTransferFunction(Node::Ptr curNode, BoundFact *newFact){
    SliceNode::Ptr node = boost::static_pointer_cast<SliceNode>(curNode);
    if (!node->assign()) return;
    if (node->assign() && 
        node->assign()->out().absloc().type() == Absloc::Register &&
	node->assign()->out().absloc().reg().isZeroFlag()) {
	    // zf should be only predecessor of this node
        parsing_printf("\t\tThe predecessor node is zf assignment!\n");
	newFact->SetPredicate(node->assign(), se.ExpandAssignment(node->assign()) );
	return;
    }

    if (node->assign()->block()->obj()->cs()->getArch() == Arch_riscv64 &&
            node->assign()->out().absloc().type() == Absloc::Register &&
            IsConditionalJump(node->assign()->insn())) {
        parsing_printf("\t\tThe predecessor node is a conditional jump (RISC-V)!\n");
        // Extract the conditional from the if node
        parsing_printf("\t\tExctact conditional node from the if node.\n");
        auto expandRet = se.ExpandAssignment(node->assign());
        if (expandRet.first->getID() != AST::V_RoseAST) {
            parsing_printf("\t\tUnexpected error! Expect an RoseAST for the predecessor node.\n");
            return;
        }
        auto roseAST = boost::static_pointer_cast<RoseAST>(expandRet.first);
        if (roseAST->val().op != ROSEOperation::ifOp) {
            parsing_printf("\t\tUnexpected error! Expect an if node in the predecessor node.\n");
            return;
        }
        auto ifAST = roseAST->child(0);
        expandRet.first = ifAST;
        newFact->SetPredicate(node->assign(), expandRet);
    }
    entryID id = node->assign()->insn().getOperation().getID();
    // The predecessor is not a conditional jump,
    // then we can determine buond fact based on the src assignment
    parsing_printf("\t\tThe predecessor node is normal node\n");
    parsing_printf("\t\t\tentry id %u\n", id);

    AbsRegion &ar = node->assign()->out();
    Instruction insn = node->assign()->insn();
    pair<AST::Ptr, bool> expandRet = se.ExpandAssignment(node->assign());

    if (expandRet.first == NULL) {
        parsing_printf("\t\t\t No semantic support for this instruction. Assume it does not affect jump target calculation. Ignore it (Treat as identity function) except for ptest. ptest should kill the current predicate\n");
	if (id == e_ptest) {
	    parsing_printf("\t\t\t\tptest instruction, kill predciate.\n");
	    newFact->pred.valid = false;
	}
	return;
    } else {
        parsing_printf("\tAST: %s\n", expandRet.first->format().c_str());
    }

    AST::Ptr calculation = expandRet.first;
    int derefSize = 0;
    if (node->assign() && node->assign()->insn().isValid() && node->assign()->insn().readsMemory()) {
        Instruction i = node->assign()->insn();
	auto ops = i.getAllOperands();
	for (auto oit = ops.begin(); oit != ops.end(); ++oit) {
	    Operand o = *oit;
	    if (o.readsMemory()) {
	        Expression::Ptr exp = o.getValue();
		derefSize = exp->size();
		break;
	    }
	}

    }
    // The bound is calculated on the expansion that keeps the widths, so that
    // a value narrower than 64 bits wraps where the instruction wraps it.
    // Everything else (aliases, relations, the predicate) uses calculation,
    // whose shape the facts are keyed by.
    AST::Ptr boundCalculation{se.ExpandAssignmentKeepWidth(node->assign())};
    if (!boundCalculation) {
        boundCalculation = calculation;
    }
    BoundCalcVisitor bcv(*newFact, node->block(), handleOneByteRead, derefSize);
    boundCalculation->accept(&bcv);
    AST::Ptr outAST;
    // If the instruction writes memory,
    // we need the AST that represents the memory access and the address.
    // When the AbsRegion represents memory,
    // the generator of the AbsRegion is set to be the AST that represents
    // the memory address during symbolic expansion.
    // In other cases, if the AbsRegion represents a register,
    // the generator is not set.
    if (ar.generator() != NULL)
        outAST = se.SimplifyAnAST(
	                       RoseAST::create(ROSEOperation(ROSEOperation::derefOp, ar.size()), ar.generator()), 
	                       SymbolicExpression::PCValue(node->assign()->addr(), 
			               insn.size(),
				       node->assign()->block()->obj()->cs()->getArch()));

    else
        outAST = VariableAST::create(Variable(ar));
/*
 * Naively, bsf and bsr produces a bound from 0 to the number of bits of the source operands.
 * In pratice, especially in libc, the real bound is usually smaller than the size of the source operand.
 * Ex 1: shl    %cl,%edx
 *       bsf    %rdx,%rcx
 * Here rcx is in range [0,31] rather than [0,63] even though rdx has 64 bits.
 *
 * Ex 2: pmovmskb %xmm0,%edx
 *       bsf    %rdx, %rdx
 * Here rdx is in range[0,15] because pmovmskb only sets the least significat 16 bits
 * In addition, overapproximation of the bound can lead to bogus control flow
 * that causes overlapping blocks or function.
 * It is important to further anaylze the operand in bsf rather than directly conclude the bound
 */
    if (id == e_bsf || id == e_bsr) {
	int size = node->assign()->insn().getOperand(0).getValue()->size();
	newFact->GenFact(outAST, new StridedInterval(StridedInterval(1,0, size * 8 - 1)), false);
        parsing_printf("\t\t\tCalculating transfer function: Output facts\n");
	newFact->Print();
	return;

    }
    if (id == e_xchg) {
        newFact->SwapFact(calculation, outAST);
        parsing_printf("\t\t\tCalculating transfer function: Output facts\n");
	newFact->Print();
	return;
    }

    if (id == e_push) {
         if (calculation->getID() == AST::V_ConstantAST) {
	     ConstantAST::Ptr c = boost::static_pointer_cast<ConstantAST>(calculation);
	     newFact->PushAConst(c->val().val);
	     parsing_printf("\t\t\tCalculating transfer function: Output facts\n");
	     newFact->Print();
	     return;
	 }
    }

    if (id == e_pop) {
        if (newFact->PopAConst(outAST)) {
	     parsing_printf("\t\t\tCalculating transfer function: Output facts\n");
	     newFact->Print();
	     return;
        }
    }

    // Assume all SETxx entry ids are contiguous
    if (id >= e_setb && id <= e_sete) {
        newFact->GenFact(outAST, new StridedInterval(1,0,1), false);
	parsing_printf("\t\t\tCalculating transfer function: Output facts\n");
	newFact->Print();
	return;
    }

    bool findBound = false;
    if (bcv.IsResultBounded(boundCalculation)) {
        findBound = true;
        parsing_printf("\t\t\tGenerate bound fact for %s\n", outAST->format().c_str());
	newFact->GenFact(outAST, new StridedInterval(*bcv.GetResultBound(boundCalculation)), false);
    }
    else {
        parsing_printf("\t\t\tKill bound fact for %s\n", outAST->format().c_str());
	newFact->KillFact(outAST, false);
    }
    if (calculation->getID() == AST::V_VariableAST) {
        // We only track alising between registers
	parsing_printf("\t\t\t%s and %s are equal\n", calculation->format().c_str(), outAST->format().c_str());
	newFact->InsertRelation(calculation, outAST, BoundFact::Equal);
    }

    newFact->AdjustPredicate(outAST, calculation);

    // Now try to track all aliasing.
    // Currently, all variables in the slice are presented as an AST
    // consists of input variables to the slice (the variables that
    // we do not know the sources of their values).
    newFact->TrackAlias(SymbolicExpression::DeepCopyAnAST(calculation), outAST, findBound);

    // Apply tracking relations to the calculation to generate a
    // potentially stricter bound
    StridedInterval *strictValue = newFact->ApplyRelations(outAST);
    if (strictValue != NULL) {
        parsing_printf("\t\t\tGenerate stricter bound fact for %s\n", outAST->format().c_str());
	newFact->GenFact(outAST, strictValue, false);
    }
    // Apply tracking relations to the calculation for expression like
    // r8 - ((r8 >> 4) << 4), which guarantees that 
    // r8 is in [0, 2^4-1]
    strictValue = newFact->ApplyRelations2(outAST);
    if (strictValue != NULL) {
        parsing_printf("\t\t\tGenerate stricter bound fact for %s\n", outAST->format().c_str());
	newFact->GenFact(outAST, strictValue, false);
    }
    parsing_printf("\t\t\tCalculating transfer function: Output facts\n");
    newFact->Print();

}

BoundFact* BoundFactsCalculator::GetBoundFactIn(Node::Ptr node) {
    auto fit = boundFactsIn.find(node);
    if (fit == boundFactsIn.end())
        return NULL;
    else
        return fit->second;
}
BoundFact* BoundFactsCalculator::GetBoundFactOut(Node::Ptr node) {
    auto fit = boundFactsOut.find(node);
    if (fit == boundFactsOut.end())
        return NULL;
    else
        return fit->second;
}
BoundFactsCalculator::~BoundFactsCalculator() {
    for (auto fit = boundFactsIn.begin(); fit != boundFactsIn.end(); ++fit)
        if (fit->second != NULL)
	    delete fit->second;
    boundFactsIn.clear();
    for (auto fit = boundFactsOut.begin(); fit != boundFactsOut.end(); ++fit)
        if (fit->second != NULL)
	    delete fit->second;
    boundFactsOut.clear();

}

void BoundFactsCalculator::CollectComparedConstants() {
    // A loop that counts towards a constant compares the counter with it.
    // Record the variable and the constant of every such comparison in the
    // slice; they are the only values a growing fact is widened to.
    comparedConstants.clear();
    NodeIterator nbegin, nend;
    slice->allNodes(nbegin, nend);
    for (; nbegin != nend; ++nbegin) {
        SliceNode::Ptr node = boost::static_pointer_cast<SliceNode>(*nbegin);
        Assignment::Ptr a = node->assign();
        if (!a || a->out().absloc().type() != Absloc::Register || !a->out().absloc().reg().isZeroFlag())
            continue;
        BoundFact bf;
        bf.SetPredicate(a, se.ExpandAssignment(a));
        if (!bf.pred.valid) continue;
        if (bf.pred.e2->getID() == AST::V_ConstantAST && bf.pred.e1->getID() != AST::V_ConstantAST) {
            ConstantAST::Ptr c = boost::static_pointer_cast<ConstantAST>(bf.pred.e2);
            comparedConstants.push_back(make_pair(bf.pred.e1, (int64_t)c->val().val));
        } else if (bf.pred.e1->getID() == AST::V_ConstantAST && bf.pred.e2->getID() != AST::V_ConstantAST) {
            ConstantAST::Ptr c = boost::static_pointer_cast<ConstantAST>(bf.pred.e1);
            comparedConstants.push_back(make_pair(bf.pred.e2, (int64_t)c->val().val));
        }
    }
}

bool BoundFactsCalculator::WidenInterval(const AST::Ptr &var, const StridedInterval &oldSI, StridedInterval &newSI) {
    /* newSI contains oldSI and has grown at one end or both. Move each end
     * that has grown to the nearest value, at or beyond it, among C - s, C
     * and C + s, where C is a constant var is compared with and s is the
     * stride of newSI, and which keeps the end on the stride of newSI.
     * For a counter that starts below C and steps up by s until it equals C,
     * C - s is where the back edge of the loop leaves it, and the iteration
     * that follows confirms it. If the counter starts at or above C, it moves
     * down, or its stride can step over C, no such value holds and the
     * iteration grows the fact again, to the next value or to no bound.
     * Each end can only move to finitely many values, so the iteration ends.
     */
    if (newSI.stride <= 0) return true;
    int64_t s = newSI.stride;
    bool growHigh = newSI.high > oldSI.high;
    bool growLow = newSI.low < oldSI.low;
    int64_t high = newSI.high, low = newSI.low;
    bool foundHigh = false, foundLow = false;
    for (const auto &cc : comparedConstants) {
        if (!(*(cc.first) == *var)) continue;
        for (int64_t d = -1; d <= 1; ++d) {
            int64_t t;
            if (__builtin_mul_overflow(d, s, &t) || __builtin_add_overflow(cc.second, t, &t)) continue;
            if (growHigh && t >= newSI.high && (t - newSI.low) % s == 0 && (!foundHigh || t < high)) {
                high = t;
                foundHigh = true;
            }
            if (growLow && t <= newSI.low && (newSI.high - t) % s == 0 && (!foundLow || t > low)) {
                low = t;
                foundLow = true;
            }
        }
    }
    if ((growHigh && !foundHigh) || (growLow && !foundLow)) return false;
    newSI.low = low;
    newSI.high = high;
    return true;
}

void BoundFactsCalculator::Widen(BoundFact &oldFact, BoundFact &newFact) {
    // newFact already contains oldFact. A variable whose interval grew
    // is widened; if it cannot be, it loses its bound.
    for (auto fit = newFact.fact.begin(); fit != newFact.fact.end();) {
        StridedInterval *oldSI = oldFact.GetBound(fit->first);
        if (oldSI == NULL || oldSI->stride < 0 || WidenInterval(fit->first, *oldSI, *(fit->second))) {
            ++fit;
            continue;
        }
        parsing_printf("\t\tNo constant to widen %s to, drop its bound\n", fit->first->format().c_str());
        delete fit->second;
        fit = newFact.fact.erase(fit);
    }
}

void BoundFactsCalculator::ClearFacts(const vector<Node::Ptr> &curNodes) {
    for (const auto &n : curNodes) {
        auto fit = boundFactsIn.find(n);
        if (fit != boundFactsIn.end()) {
            delete fit->second;
            boundFactsIn.erase(fit);
        }
        fit = boundFactsOut.find(n);
        if (fit != boundFactsOut.end()) {
            delete fit->second;
            boundFactsOut.erase(fit);
        }
    }
}

void BoundFactsCalculator::SetSCCToUnknown(const vector<Node::Ptr> &curNodes) {
    // The iteration over this SCC stopped before its facts were stable.
    // Every node of the SCC is reachable from every other one, so no node
    // can keep a bound from it: each node gets no fact on its input, and
    // its output is what its own instruction gives from that.
    for (const auto &curNode : curNodes) {
        if (boundFactsIn.find(curNode) != boundFactsIn.end() && boundFactsIn[curNode] != NULL)
            delete boundFactsIn[curNode];
        boundFactsIn[curNode] = new BoundFact();
        BoundFact* newFactOut = new BoundFact();
        if (!slice->isExitNode(curNode))
            CalcTransferFunction(curNode, newFactOut);
        if (boundFactsOut.find(curNode) != boundFactsOut.end() && boundFactsOut[curNode] != NULL)
            delete boundFactsOut[curNode];
        boundFactsOut[curNode] = newFactOut;
    }
}
