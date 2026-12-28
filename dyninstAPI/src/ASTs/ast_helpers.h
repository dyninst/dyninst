#ifndef DYNINST_DYNINSTAPI_AST_HELPERS_H
#define DYNINST_DYNINSTAPI_AST_HELPERS_H

#include "addressSpace.h"
#include "codegen/codegen.h"
#include "emitter.h"
#include "registerSpace/registerSpace.h"

#include <cstdint>
#include <cstdio>

#if defined(DYNINST_CODEGEN_ARCH_POWER)
#include "inst-power.h"
#elif defined(DYNINST_CODEGEN_ARCH_I386) || defined(DYNINST_CODEGEN_ARCH_X86_64)
#include "emit-x86.h"
#include "inst-x86.h"
#elif defined(DYNINST_CODEGEN_ARCH_AARCH64)
#include "codegen/emitters/aarch64/EmitterAarch64.h"
#elif defined(DYNINST_CODEGEN_ARCH_AMDGPU_GFX9_CODEGEN)
#include "codegen/emitters/amdgpu/emit-amdgpu.h"
#else
#error "Unknown architecture in ast.h"
#endif

#define RETURN_KEPT_REG(r)                                                                         \
  do {                                                                                             \
    if(previousComputationValid(r, gen)) {                                                         \
      decUseCount(gen);                                                                            \
      gen.rs()->incRefCount(r);                                                                    \
      return true;                                                                                 \
    }                                                                                              \
  } while(0)

#define ERROR_RETURN                                                                               \
  do {                                                                                             \
    fprintf(stderr, "[%s:%d] ERROR: failure to generate operand\n", __FILE__, __LINE__);           \
    return false;                                                                                  \
  } while(0)

// A load or store moves 1, 2, 4 or 8 bytes. For any other size the emitters
// emit nothing or move only part of it, so such an access (of a whole array
// or structure, say) is reported and no code is generated for the snippet:
// reportUnsupportedAccessSize returns true. An 8-byte access in a mutatee
// with 4-byte addresses moves the low 4 bytes, which a snippet may intend;
// it gets a warning on stderr, once, and its code is generated.
bool reportUnsupportedAccessSize(int size, unsigned addressWidth, char const *access);

// The size of a load or store through a pointer. What the pointer points to
// can have no size (a void pointer); the access then has the size of an
// address. Emitters differed: aarch64 and PowerPC did this, x86 emitted no
// instruction.
inline int sizeThroughPointer(int size, unsigned addressWidth) {
  return size == 0 ? static_cast<int>(addressWidth) : size;
}

// True if 'op' moves no data to or from memory, or 'size' is one it can move.
// Otherwise the size has been reported (reportUnsupportedAccessSize) and no
// code is to be generated.
bool accessSizeSupported(opCode op, int size, codeGen &gen);

// The ASTs emit through these three, not through Emitter::emitV, emitVload
// and emitVstore themselves, so that no size reaches an emitter unchecked.
// The arguments are the emitter's. If accessSizeSupported is false they emit
// nothing and return false.
bool emitCheckedV(opCode op, Dyninst::Register src1, Dyninst::Register src2, Dyninst::Register dst,
                  codeGen &gen, int size, bool s = true);
bool emitCheckedVload(opCode op, Dyninst::Address src1, Dyninst::Register src2,
                      Dyninst::Register dst, codeGen &gen, int size);
bool emitCheckedVstore(opCode op, Dyninst::Register src1, Dyninst::Register src2,
                       Dyninst::Address dst, codeGen &gen, int size);

#define REGISTER_CHECK(r)                                                                          \
  do {                                                                                             \
    if((r) == Dyninst::Null_Register) {                                                            \
      fprintf(stderr, "[%s: %d] ERROR: returned register invalid\n", __FILE__, __LINE__);          \
      return false;                                                                                \
    }                                                                                              \
  } while(0)

#endif
