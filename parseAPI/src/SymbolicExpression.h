#ifndef SYMBOLIC_EXPRESSION_H
#define SYMBOLIC_EXPRESSION_H

#include "DynAST.h"
#include "Absloc.h"
#include "CodeSource.h"
#include <stddef.h>
#include <stdint.h>
#include <utility>
#include <map>
using Dyninst::AST;
using namespace Dyninst;
// This class tracks the expanded assignments,
// and also provides several helper functions for manipulating ASTs
class SymbolicExpression {

    dyn_hash_map<Assignment::Ptr, AST::Ptr, Assignment::AssignmentPtrHasher> expandCache;
    // The expansion of each assignment before simplification, and the
    // expansion simplified with its widths kept
    dyn_hash_map<Assignment::Ptr, AST::Ptr, Assignment::AssignmentPtrHasher> rawCache;
    dyn_hash_map<Assignment::Ptr, AST::Ptr, Assignment::AssignmentPtrHasher> widthCache;

public:

    // What a simplification does with the extract, extend and concat
    // operations of values narrower than 64 bits. Widths::keep leaves them in
    // the expression, so that a calculation can wrap at the width of the
    // value. Widths::drop replaces them by their first operand, which is the
    // shape the jump-table matchers, the facts and the predicates expect.
    enum class Widths { drop, keep };
    AST::Ptr SimplifyRoot(AST::Ptr ast, Address addr, bool keepMultiOne = false, Widths widths = Widths::drop);
    AST::Ptr SimplifyAnAST(AST::Ptr ast, Address addr, bool keepMultiOne = false, Widths widths = Widths::drop);
    static AST::Ptr SubstituteAnAST(AST::Ptr ast, const std::map<AST::Ptr, AST::Ptr>& aliasMap);
    static AST::Ptr DeepCopyAnAST(AST::Ptr ast);
    static bool ContainAnAST(AST::Ptr root, AST::Ptr check);
    bool ReadMemory(Address addr, uint64_t &val, int size);
    ParseAPI::CodeSource* cs; 
    // For archive, there are overlapping regions.
    // Need to use the right region.
    ParseAPI::CodeRegion* cr;
    std::pair<AST::Ptr, bool> ExpandAssignment(Assignment::Ptr, bool keepMultiOne = false);
    // The expansion of the assignment simplified with Widths::keep, or a null
    // pointer if it has none. Only the bound calculation uses it: facts,
    // aliases and predicates are keyed by the expansion without widths.
    AST::Ptr ExpandAssignmentKeepWidth(Assignment::Ptr);

    //On x86 and x86-64, the value of PC is post-instruction, 
    // which is the current address plus the length of the instruction.
    // On ARMv8, the value of PC is pre-instruction,
    // which is the current address
    static Address PCValue(Address cur, size_t insnSize, Architecture a);


};

#endif
