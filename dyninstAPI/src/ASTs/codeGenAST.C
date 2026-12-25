#include "addressSpace.h"
#include "ast_helpers.h"
#include "BPatch.h"
#include "BPatch_type.h"
#include "Buffer.h"
#include "codegen/codegen.h"
#include "ASTs/codeGenAST.h"
#include "debug.h"
#include "Point.h"
#include "registerSpace/registerSpace.h"

#include <iostream>
#include <sstream>

namespace Dyninst { namespace DyninstAPI {

void codeGenAST::setType(BPatch_type *t) {
  bptype = t;
  if(t != NULL) {
    size = t->getSize();
  }
}

// This name is a bit of a misnomer. It's not the strict use count; it's the
// use count modified by whether a node can be kept or not. We can treat
// un-keepable nodes (AKA those that don't strictly depend on their AST inputs)
// as multiple different nodes that happen to have the same children; keepable
// nodes are the "same". If that makes any sense.
//
// In any case, we use the following algorithm to set use counts:
//
// DFS through the AST graph.
// If an AST can be kept:
//  Increase its use count;
//  Return.
// If an AST cannot be kept:
//  Recurse to each child;
//  Return
//
// The result is all nodes having counts of 0, 1, or >1. These mean:
// 0: node cannot be kept, or is only reached via a keepable node.
// 1: Node can be kept, but doesn't matter as it's only used once.
// >1: keep result in a register.

void codeGenAST::setUseCount() {
  if(useCount) {
    // If the useCount is 1, then it means this node can
    // be shared, and there is a copy. In that case, we assume
    // that when this particular incarnation is generated, the
    // result will already be calculated and sitting in a register.
    // Since that's the case, just up the useCount so we know when
    // we can free said register.
    useCount++;
    return;
  }
  if(canBeKept()) {
    useCount++;
    // We purposefully fall through... if our use count
    // is 1, we'll have to calculate this node instead of
    // keeping it around. In that case, see if any of the
    // children are shared (because we can reuse them when
    // calculating this guy)
  }
  // We can't be kept, but maybe our children can.
  for(unsigned i = 0; i < children.size(); i++) {
    children[i]->setUseCount();
  }
}

void codeGenAST::cleanUseCount() {
  useCount = 0;

  for(unsigned i = 0; i < children.size(); i++) {
    children[i]->cleanUseCount();
  }
}

// Allocate a register and make it available for sharing if our
// node is shared
Dyninst::Register codeGenAST::allocateAndKeep(codeGen &gen) {
  ast_printf("Allocating register for node %p, useCount %d\n", (void *)this, useCount);
  // Allocate a register
  Dyninst::Register dest = gen.rs()->allocateRegister(gen);

  ast_printf("Allocator returned %u\n", dest);
  assert(dest != Dyninst::Null_Register);

  if(useCount > 1) {
    ast_printf("Adding kept register %u for node %p: useCount %d\n", dest, (void *)this, useCount);
    // If use count is 0 or 1, we don't want to keep
    // it around. If it's > 1, then we can keep the node
    // (by construction) and want to since there's another
    // use later.
    gen.tracker()->addKeptRegister(gen, this, dest);
  }
  return dest;
}

//
// This procedure generates code for an AST DAG. If there is a sub-graph
// being shared between more than 1 node, then the code is generated only
// once for this sub-graph and the register where the return value of the
// sub-graph is stored, is kept allocated until the last node sharing the
// sub-graph has used it (freeing it afterwards). A count called "useCount"
// is used to determine whether a particular node or sub-graph is being
// shared. At the end of the call to generate code, this count must be 0
// for every node. Another important issue to notice is that we have to make
// sure that if a node is not calling generate code recursively for either
// its left or right operands, we then need to make sure that we update the
// "useCount" for these nodes (otherwise we might be keeping registers
// allocated without reason).
//
// This code was modified in order to set the proper "useCount" for every
// node in the DAG before calling the original generateCode procedure (now
// generateCode_phase2). This means that we are traversing the DAG twice,
// but with the advantage of potencially generating more efficient code.
//
// Note: a complex Ast DAG might require more registers than the ones
// currently available. In order to fix this problem, we will need to
// implement a "virtual" register allocator - naim 11/06/96
//
bool codeGenAST::generateCode(codeGen &gen, Address &retAddr, Dyninst::Register &retReg) {
  static bool entered = false;

  bool ret = true;

  bool top_level;
  if(entered) {
    top_level = false;
  } else {
    entered = true;
    top_level = true;
  }

  entered = true;

  cleanUseCount();
  setUseCount();
  setVariableAST(gen);
  ast_printf("====== Code Generation Start ===== \n");
  ast_cerr << format("");
  ast_printf("\n\n");

  // We can enter this guy recursively... inst-ia64 goes through
  // emitV and calls generateCode on the frame pointer AST. Now, it
  // really shouldn't, but them's the breaks. So we only want
  // to build a regTracker if there isn't one already...
  if(top_level) {
    gen.setRegTracker(new regTracker_t);
  }

  // note: this could return the value "(Address)(-1)" -- csserra
  if(!generateCode_phase2(gen, retAddr, retReg)) {
    fprintf(stderr, "WARNING: failed in generateCode internals!\n");
    ret = false;
  }

  if(top_level) {
    delete gen.tracker();
    gen.setRegTracker(NULL);
  }

  if(top_level) {
    entered = false;
  }
  return ret;
}

bool codeGenAST::generateCode(codeGen &gen) {
  Address unused = ADDR_NULL;
  Dyninst::Register unusedReg = Dyninst::Null_Register;
  bool ret = generateCode(gen, unused, unusedReg);
  gen.rs()->freeRegister(unusedReg);

  return ret;
}

bool codeGenAST::previousComputationValid(Dyninst::Register &reg, codeGen &gen) {
  Dyninst::Register keptReg = gen.tracker()->hasKeptRegister(this);
  if(keptReg != Dyninst::Null_Register) {
    reg = keptReg;
    ast_printf("Returning previously used register %u for node %p\n", reg, (void *)this);
    return true;
  }
  return false;
}

bool codeGenAST::initRegisters(codeGen &g) {
  bool ret = true;
  for(unsigned i = 0; i < children.size(); i++) {
    if(!children[i]->initRegisters(g)) {
      ret = false;
    }
  }
  return ret;
}

BPatch_type *codeGenAST::checkType(BPatch_function *) {
  return BPatch::bpatch->type_Untyped;
}

// Our children may have incorrect useCounts (most likely they
// assume that we will not bother them again, which is wrong)
void codeGenAST::fixChildrenCounts() {
  for(unsigned i = 0; i < children.size(); i++) {
    children[i]->setUseCount();
  }
}

// Occasionally, we do not call .generateCode_phase2 for the referenced node,
// but generate code by hand. This routine decrements its use count properly
void codeGenAST::decUseCount(codeGen &gen) {
  if(useCount == 0) {
    return;
  }

  useCount--;

  if(useCount == 0) {
    gen.tracker()->removeKeptRegister(gen, this);
  }
}

bool codeGenAST::generate(Dyninst::PatchAPI::Point *point, Buffer &buffer) {
  // For now, be really inefficient. Yay!
  codeGen gen(1024);
  instPoint *ip = IPCONV(point);

  gen.setPoint(ip);
  gen.setRegisterSpace(registerSpace::actualRegSpace(ip));
  gen.setAddrSpace(ip->proc());
  if(!generateCode(gen)) {
    return false;
  }

  unsigned char *start_ptr = (unsigned char *)gen.start_ptr();
  unsigned char *cur_ptr = (unsigned char *)gen.cur_ptr();
  buffer.copy(start_ptr, cur_ptr);

  return true;
}

std::string codeGenAST::format(std::string indent) {
  std::stringstream ret;
  ret << indent << "Default/" << std::hex << this << "()\n";
  return ret.str();
}

}}

bool reportUnsupportedAccessSize(int size, unsigned addressWidth, char const *access) {
  // Size 0 is a type without a size. For an access through a pointer the
  // caller has made it the address width (sizeThroughPointer); elsewhere the
  // emitters treat it as they did.
  if(size == 0) return false;
  if(size == 8 && addressWidth < 8) {
    // Once is enough: the message does not depend on the access.
    static bool warned = false;
    if(!warned) {
      warned = true;
      std::cerr << "Dyninst warning: a " << access << " of 8 bytes moves only the low "
                << addressWidth << " bytes in this mutatee\n";
    }
    return false;
  }
  if(size == 1 || size == 2 || size == 4 || size == 8) {
    return false;
  }
  std::ostringstream msg;
  msg << "cannot " << access << " " << size << " bytes in one access: a snippet loads and stores "
      << "1, 2, 4 or 8 bytes. Use the variable's address, or give it a type of the size to access "
      << "with BPatch_variableExpr::setType.";
  showErrorCallback(109, msg.str());
  return true;
}

namespace {
// What 'op' does to memory, or nullptr if it moves no data to or from it (it
// computes an address, say, or works on registers).
char const *memoryAccess(opCode op) {
  switch(op) {
    case loadOp:
    case loadFrameRelativeOp:
    case loadRegRelativeOp:
    case loadIndirOp:
      return "load";
    case storeOp:
    case storeFrameRelativeOp:
    case storeIndirOp:
      return "store";
    default:
      return nullptr;
  }
}
}

bool accessSizeSupported(opCode op, int size, codeGen &gen) {
  char const *access = memoryAccess(op);
  return !access || !reportUnsupportedAccessSize(size, gen.addrSpace()->getAddressWidth(), access);
}

bool emitCheckedV(opCode op, Dyninst::Register src1, Dyninst::Register src2, Dyninst::Register dst,
                  codeGen &gen, int size, bool s) {
  if(!accessSizeSupported(op, size, gen)) return false;
  gen.emitter()->emitV(op, src1, src2, dst, gen, size, gen.addrSpace(), s);
  return true;
}

bool emitCheckedVload(opCode op, Dyninst::Address src1, Dyninst::Register src2,
                      Dyninst::Register dst, codeGen &gen, int size) {
  if(!accessSizeSupported(op, size, gen)) return false;
  gen.emitter()->emitVload(op, src1, src2, dst, gen, size, gen.addrSpace());
  return true;
}

bool emitCheckedVstore(opCode op, Dyninst::Register src1, Dyninst::Register src2,
                       Dyninst::Address dst, codeGen &gen, int size) {
  if(!accessSizeSupported(op, size, gen)) return false;
  gen.emitter()->emitVstore(op, src1, src2, dst, gen, size, gen.addrSpace());
  return true;
}
