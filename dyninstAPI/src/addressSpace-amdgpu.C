#include "ASTs/codeGenAST.h"
#include "Architecture.h"
#include "Instruction.h"
#include "addressSpace.h"
#include "codegen/emitters/amdgpu/emit-amdgpu.h"

#include <vector>

namespace di = Dyninst::InstructionAPI;
namespace da = Dyninst::DyninstAPI;

using codeGenASTPtr = da::codeGenASTPtr;

bool AddressSpace::getDynamicCallSiteArgs(di::Instruction, Address,
                                          std::vector<codeGenASTPtr> &) {
  assert(!"Not implemented for AMDGPU");
  return false;
}

// The emitter of the instrumented object's generation. Code after this point
// reaches the generation only through EmitterAmdgpu's virtual methods.
Emitter *AddressSpace::getEmitter() {
  assert(Dyninst::isArchitectureAMDGPU(getArch()) && "getEmitter: non-AMDGPU address space");
  EmitterAmdgpu *const emitter = amdgpuEmitter(getArch());
  assert(emitter && "getEmitter: no emitter is built for this AMDGPU generation");
  return emitter;
}
