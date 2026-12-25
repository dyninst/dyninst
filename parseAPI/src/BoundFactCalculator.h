#ifndef BOUND_FACTS_CALCULATOR_H
#define BOUND_FACTS_CALCULATOR_H

#include "ThunkData.h"
#include "BoundFactData.h"
#include "CFG.h"
#include "SymbolicExpression.h"
#include "slicing.h"

#include <vector>
#include <unordered_set>
#include <unordered_map>

using namespace Dyninst;
using namespace Dyninst::ParseAPI;

// To avoid the bound fact calculation from deadlock
#define IN_QUEUE_LIMIT 10

// When an SCC is iterated with widening, a node's facts are widened once
// they have grown this many times with all of its predecessors calculated
#define WIDEN_AFTER_CHANGES 2


class BoundFactsCalculator {
    BoundFactsType boundFactsIn, boundFactsOut;
    ParseAPI::Function *func;
    GraphPtr slice;
    bool firstBlock;
    bool handleOneByteRead;
    SymbolicExpression &se;

    // The constants that a flag-setting instruction in the slice
    // compares a variable with: the thresholds for widening
    std::vector<std::pair<AST::Ptr, int64_t> > comparedConstants;

    BoundFact* Meet(Node::Ptr curNode, bool &allPredsCalculated);
    void CalcTransferFunction(Node::Ptr curNode, BoundFact *newFact);
    void CollectComparedConstants();
    void Widen(BoundFact &oldFact, BoundFact &newFact);
    bool WidenInterval(const AST::Ptr &var, const StridedInterval &oldSI, StridedInterval &newSI);
    void ClearFacts(const std::vector<Node::Ptr> &curNodes);
    void SetSCCToUnknown(const std::vector<Node::Ptr> &curNodes);

    std::unordered_map<Node::Ptr, int, Node::NodePtrHasher> analysisOrder, nodeColor;
    vector<Node::Ptr> reverseOrder;
    int orderStamp{};
    
    void DetermineAnalysisOrder();
    void NaturalDFS(Node::Ptr);
    void ReverseDFS(Node::Ptr);
    bool HasIncomingEdgesFromLowerLevel(int curOrder, std::vector<Node::Ptr>& curNodes);

public:
    bool CalculateBoundedFacts();

    BoundFactsCalculator(ParseAPI::Function *f, GraphPtr s, bool first,
                         bool oneByteRead, SymbolicExpression &sym)
        : func(f), slice(s), firstBlock(first), handleOneByteRead(oneByteRead),
          se(sym) {}

    BoundFact *GetBoundFactIn(Node::Ptr node);
    BoundFact *GetBoundFactOut(Node::Ptr node);
    ~BoundFactsCalculator();
};

#endif
