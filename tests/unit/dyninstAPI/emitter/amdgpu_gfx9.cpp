#include "Architecture.h"
#include "dyninstAPI/src/binaryEdit.h"
#include "dyninstAPI/src/codegen/emitters/amdgpu/emit-amdgpu.h"
#include "registerSpace/registerSpace.h"
#include "registerSpace/RegisterConversion.h"
#include "registers/MachRegister.h"
#include "registers/abstract_regs.h"
#include "emitter_test.h"

#include <cstdio>

// Checks the exact bytes the emitter of generation `arch` writes. Every gfx9 generation encodes
// these instructions identically, so the expected bytes are the same for each. `s0` is the
// generation's s0 register, and `name` labels the output.
static bool checkGeneration(char const *name, Dyninst::Architecture arch, Dyninst::MachRegister s0) {
  using Dyninst::verify_emitter;
  using Dyninst::emitter_buffer_t;
  using namespace NS_amdgpu;

  std::printf("== %s\n", name);

  // The codegen register of s<n>: convertRegID gives its operand code. A register block is named
  // by its first register.
  auto sreg = [s0](uint32_t n) {
    return convertRegID(Dyninst::MachRegister(s0.val() + static_cast<int32_t>(n)));
  };

  auto *rs = registerSpace::getRegisterSpaceForArch(arch);

  constexpr auto buffer_size = 128;

  codeGen gen(buffer_size);
  // Use the generation's emitter directly: AddressSpace::getEmitter() picks it by the loaded
  // object's architecture, and this test loads no object.
  EmitterAmdgpu *const emitter = amdgpuEmitter(arch);
  gen.setCodeEmitter(emitter);
  gen.setRegisterSpace(rs);

  bool failed = false;

  // Move value from s0 to s1
  emitter->emitMoveRegToReg(sreg(0), sreg(1), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x00,0x00,0x81,0xbe                      // s_mov_b32 s1, s0
  }});

  // Move s[2:3] to s[4:5]
  Register regBlock2To3 = sreg(2);
  Register regBlock4To5 = sreg(4);
  emitter->emitMoveRegBlock(regBlock2To3, regBlock4To5, /* numRegs = */ 2, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<8>{{
    0x02, 0x00, 0x84, 0xbe,                  // s_mov_b32 s4, s2
    0x03, 0x00, 0x85, 0xbe                   // s_mov_b32 s5, s3
  }});

  // Load 64-bit immediate into register pair s[0:1]
  // s0 contains lower 32 bits
  // s1 contains upper 32 bits
  Register regBlock0To1 = sreg(0);
  emitter->emitLoadConst(regBlock0To1, (uint64_t)0x123456789, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<16>{{
    0xff,0x00,0x80,0xbe,0x89,0x67,0x45,0x23, // s_mov_b32 s0, 0x23456789
    0xff,00,0x81,0xbe,0x01,0x00,0x00,0x00    // s_mov_b32 s1, 0x1
  }});

  // Load a dword from s[2:3] into s4
  emitter->emitLoadIndir(sreg(4), regBlock2To3, 1, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x02,0xc0,0x00,0x00,0x00,0x00, // s_load_dword s4, s[2:3], 0x0
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Load a dword from s[2:3] + 1234 into s4
  emitter->emitLoadRelative(sreg(4), 0x1234, regBlock2To3, 1, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x02,0xc0,0x34,0x12,0x00,0x00, // s_load_dword s4, s[2:3], 0x1234
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Load 2 dwords from s[2:3] + 0x1234 into s[4:5]
  emitter->emitLoadRelative(regBlock4To5, 0x1234, regBlock2To3, 2, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x06,0xc0,0x34,0x12,0x00,0x00, // s_load_dwordx2 s[4:5], s[2:3], 0x1234
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Load 4 dwords from s[2:3] + 0x1234 into s[4:7]
  Register regBlock4To7 = sreg(4);
  emitter->emitLoadRelative(regBlock4To7, 0x1234, regBlock2To3, 4, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x0a,0xc0,0x34,0x12,0x00,0x00, // s_load_dwordx4 s[4:7], s[2:3], 0x1234
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Load 8 dwords from s[2:3] + 0x1234 into s[4:11]
  Register regBlock4To11 = sreg(4);
  emitter->emitLoadRelative(regBlock4To11, 0x1234, regBlock2To3, 8, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x0e,0xc0,0x34,0x12,0x00,0x00, // s_load_dwordx8 s[4:11], s[2:3], 0x1234
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Load 16 dwords from s[2:3] + 0x1234 into s[4:19]
  Register regBlock4To19 = sreg(4);
  emitter->emitLoadRelative(regBlock4To19, 0x1234, regBlock2To3, 16, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x12,0xc0,0x34,0x12,0x00,0x00, // s_load_dwordx16 s[4:19], s[2:3], 0x1234
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Store a dword from s4 to s[2:3]
  emitter->emitStoreIndir(regBlock2To3, sreg(4), 1, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x42,0xc0,0x00,0x00,0x00,0x00, // s_store_dword s4, s[2:3], 0x0
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Store a dword from s4 to s[2:3] + 1234
  emitter->emitStoreRelative(sreg(4), 0x1234, regBlock2To3, 1, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x42,0xc0,0x34,0x12,0x00,0x00, // s_store_dword s4, s[2:3], 0x1234
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Store 2 dwords from s[4:5] to s[2:3] + 0x1234
  emitter->emitStoreRelative(regBlock4To5, 0x1234, regBlock2To3, 2, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x46,0xc0,0x34,0x12,0x00,0x00, // s_store_dwordx2 s[4:5], s[2:3], 0x1234
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // Store 4 dwords from s[4:7] to s[2:3] + 0x1234
  emitter->emitStoreRelative(regBlock4To7, 0x1234, regBlock2To3, 4, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<12>{{
    0x01,0x01,0x4a,0xc0,0x34,0x12,0x00,0x00, // s_store_dwordx4 s[4:7], s[2:3], 0x1234
    0x00,0x00,0x8c,0xbf                      // s_waitcnt vmcnt(0) expcnt(0) lgkmcnt(0)
  }});

  // scc = s1 < s2
  emitter->emitRelOp(lessOp, /*SCC_DUMMY=*/0, sreg(1), sreg(2), gen, 0);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x04,0xbf                      // s_cmp_lt_i32 s1, s2
  }});

  // scc = s1 <= s2
  emitter->emitRelOp(leOp, /*SCC_DUMMY=*/0, sreg(1), sreg(2), gen, 0);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x05,0xbf                      // s_cmp_le_i32 s1, s2
  }});

  // scc = s1 > 2
  emitter->emitRelOp(greaterOp, /*SCC_DUMMY=*/0, sreg(1), sreg(2), gen, 0);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x02,0xbf                      // s_cmp_gt_i32 s1, s2
  }});

  // scc = s1 >= s2
  emitter->emitRelOp(geOp, /*SCC_DUMMY=*/0, sreg(1), sreg(2), gen, 0);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,03,0xbf                        // s_cmp_ge_i32 s1, s2
  }});

  // scc = s1 == s2
  emitter->emitRelOp(eqOp, /*SCC_DUMMY=*/0, sreg(1), sreg(2), gen, 0);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x00,0xbf                      // s_cmp_eq_i32 s1, s2
  }});

  // scc = s1 != s2
  emitter->emitRelOp(neOp, /*SCC_DUMMY=*/0, sreg(1), sreg(2), gen, 0);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x01,0xbf                      // s_cmp_lg_i32 s1, s2
  }});

  // s5 = scc
  emitter->emitSccSave(sreg(5), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x81,0x80,0x05,0x85                      // s_cselect_b32 s5, 1, 0
  }});

  // scc = s5 != 0
  emitter->emitSccRestore(sreg(5), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x05,0x81,0x05,0x86                      // s_and_b32 s5, s5, 1
  }});

  // s3 = s1 + s2
  emitter->emitOp(plusOp, sreg(3), sreg(1), sreg(2), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x03,0x81                      // s_add_i32 s3, s1, s2
  }});

  // s3 = s1 - s2
  emitter->emitOp(minusOp, sreg(3), sreg(1), sreg(2), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x83,0x81                      // s_sub_i32 s3, s1, s2
  }});

  // s3 = s1 * s2
  emitter->emitOp(timesOp, sreg(3), sreg(1), sreg(2), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x03,0x92                      // s_mul_i32 s3, s1, s2
  }});

  // s3 = s1 | s2
  emitter->emitOp(orOp, sreg(3), sreg(1), sreg(2), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x03,0x87                      // s_or_b32 s3, s1, s2
  }});

  // s3 = s1 & s2
  emitter->emitOp(andOp, sreg(3), sreg(1), sreg(2), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x03,0x86                      // s_and_b32 s3, s1, s2
  }});

  // s3 = s1 ^ s2
  emitter->emitOp(xorOp, sreg(3), sreg(1), sreg(2), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x01,0x02,0x03,0x88                      // s_xor_b32 s3, s1, s2
  }});

  // emit 1 no op
  emitter->emitNops(1, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x00,0x00,0x80,0xbf                      // s_nop 0
  }});

  // emit 5 no ops
  emitter->emitNops(5, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x04,0x00,0x80,0xbf                      // s_nop 4
  }});

  // We add a 32-bit constant to a 64-bit value
  // s[2:3] = s[2:3] + 0x1234
  //
  // s2 contains lower 32 bits. The addition is broken into two operations as follows:
  // s2 = s2 + 0x1234, scc = carry
  // s3 = s3 + 0 + scc (add with carry)
  emitter->emitAddConstantToRegPair(regBlock2To3, 0x1234, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<16>{{
    0x02,0xff,0x02,0x80,0x34,0x12,0x00,0x00, // s_add_u32 s2, s2, 0x1234
    0x03,0xff,0x03,0x82,0x00,0x00,0x00,0x00  // s_addc_u32 s3, s3, 0
  }});

  emitter->emitEndProgram(gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<4>{{
    0x00,0x00,0x81,0xbf                      // s_endpgm
  }});

  // s0 = 0x1234
  emitter->emitMovLiteral(sreg(0), 0x1234, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<8>{{
    0xff,0x00,0x80,0xbe,0x34,0x12,0x00,0x00  // s_mov_b32 s0, 0x1234
  }});

  emitter->emitScalarDataCacheWriteback(gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<8>{{
    0x00,0x00,0x84,0xc0,0x00,0x00,0x00,0x00  // s_dcache_wb
  }});

  // Atomically add s0 to the 4-byte variable at address held in s[2:3]
  emitter->emitAtomicAdd(regBlock2To3, sreg(0), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<8>{{
    0x01,0x00,0x0a,0xc2,0x00,0x00,0x00,0x00  // s_atomic_add s0, s[2:3], 0x0
  }});

  // Atomically subtract s0 from the 4-byte variable at address held in s[2:3]
  emitter->emitAtomicSub(regBlock2To3, sreg(0), gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<8>{{
    0x01,0x00,0x0e,0xc2,0x00,0x00,0x00,0x00  // s_atomic_sub s8, s[2:3], 0x0
  }});

  // Jump from 0x1000 to 0x2000 with the PC in s[4:5] and the distance in s[6:7]. s_getpc_b64 gives
  // the address after itself, 0x1004, so the distance is 0xffc.
  emitter->emitLongJump(sreg(4), sreg(6), /* from = */ 0x1000, /* to = */ 0x2000, gen);
  failed |= !verify_emitter(gen, emitter_buffer_t<32>{{
    0x00,0x1c,0x84,0xbe,                     // s_getpc_b64 s[4:5]
    0xff,0x00,0x86,0xbe,0xfc,0x0f,0x00,0x00, // s_mov_b32 s6, 0xffc
    0xff,0x00,0x87,0xbe,0x00,0x00,0x00,0x00, // s_mov_b32 s7, 0x0
    0x04,0x06,0x04,0x80,                     // s_add_u32 s4, s4, s6
    0x05,0x07,0x05,0x82,                     // s_addc_u32 s5, s5, s7
    0x04,0x1d,0x80,0xbe                      // s_setpc_b64 s[4:5]
  }});

  return !failed;
}

int main() {
  bool ok = true;
  ok &= checkGeneration("gfx908", Dyninst::Arch_amdgpu_gfx908, Dyninst::amdgpu_gfx908::s0);
  ok &= checkGeneration("gfx90a", Dyninst::Arch_amdgpu_gfx90a, Dyninst::amdgpu_gfx90a::s0);
  ok &= checkGeneration("gfx940", Dyninst::Arch_amdgpu_gfx940, Dyninst::amdgpu_gfx940::s0);
  ok &= checkGeneration("gfx950", Dyninst::Arch_amdgpu_gfx950, Dyninst::amdgpu_gfx950::s0);
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

/*

These require a valid baseTramp (codeGen::bt())

  bool emitBTRestores(baseTramp* bt, codeGen &gen);
  bool emitBTSaves(baseTramp* bt, codeGen &gen);
  void emitLoadFrameAddr(Register dest, Address offset, codeGen &gen);
  void emitLoadOrigFrameRelative(Register dest, Address offset, codeGen &gen);
  void emitLoadOrigRegRelative(Register dest, Address offset, Register base, codeGen &gen, bool store);
  void emitLoadOrigRegister(Address register_num, Register dest, codeGen &gen);
  void emitStoreFrameRelative(Address offset, Register src, Register scratch, int size, codeGen &gen);
  void emitStoreOrigRegister(Address register_num, Register dest, codeGen &gen);

These aren't tested.
  void emitConditionalBranch(bool onConditionTrue, int16_t wordOffset, codeGen &gen);
  void emitShortJump(int16_t wordOffset, codeGen &gen);
  codeBufIndex_t emitIf(Register expr_reg, Register target, RegControl rc, codeGen &gen);

These need to expand over many 'opcode' values

  void emitOpRegImm64(unsigned opcode, unsigned opcode_ext, Register rm_reg, int imm, bool is_64, codeGen &gen);
  void emitRelOpImm(unsigned op, Register dest, Register src1, RegValue src2imm, codeGen &gen, bool s);

These are not implemented
  Register emitCall(opCode op, codeGen &gen, const std::vector<codeGenASTPtr> &operands, bool noCost, func_instance *callee);
  bool emitCallInstruction(codeGen &gen, func_instance *target, Register ret);
  void emitGetParam(Register dest, Register param_num, instPoint::Type pt_type, opCode op, bool addr_of, codeGen &gen);
  bool emitPLTCall(func_instance *dest, codeGen &gen);
  bool emitPLTJump(func_instance *dest, codeGen &gen);
  void emitOpImm(unsigned opcode1, unsigned opcode2, Register dest, Register src1, RegValue src2imm, codeGen &gen);
  void emitLoad(Register dest, Address addr, int size, codeGen &gen);
  void emitDiv(Register dest, Register src1, Register src2, codeGen &gen, bool s);
  bool emitCallRelative(Register, Address, Register, codeGen &) {assert (0); return false; }
  void emitLoadShared(opCode op, Register dest, const image_variable *var, bool is_local, int size, codeGen &gen, Address offset);
  void emitLoadFrameAddr(Register dest, Address offset, codeGen &gen);
  void emitLoadOrigFrameRelative(Register dest, Address offset, codeGen &gen);
  void emitLoadOrigRegRelative(Register dest, Address offset, Register base, codeGen &gen, bool store);
  void emitLoadOrigRegister(Address register_num, Register dest, codeGen &gen);
  void emitStoreOrigRegister(Address register_num, Register dest, codeGen &gen);
  void emitStore(Address addr, Register src, int size, codeGen &gen);
  void emitStoreFrameRelative(Address offset, Register src, Register scratch, int size, codeGen &gen);
  void emitStoreRelative(Register source, Address offset, Register base, int size, codeGen &gen);
  void emitStoreShared(Register source, const image_variable *var, bool is_local, int size, codeGen &gen);
  bool emitMoveRegToReg(registerSlot *src, registerSlot *dest, codeGen &gen);
  Register emitCall(opCode op, codeGen &gen, const std::vector<codeGenASTPtr> &operands, bool noCost, func_instance *callee);
  void emitGetRetVal(Register dest, bool addr_of, codeGen &gen);
  void emitGetRetAddr(Register dest, codeGen &gen);
  void emitGetParam(Register dest, Register param_num, instPoint::Type pt_type, opCode op, bool addr_of, codeGen &gen);
  void emitASload(int ra, int rb, int sc, long imm, Register dest, int stackShift, codeGen &gen);
  void emitCSload(int ra, int rb, int sc, long imm, Register dest, codeGen &gen);
  void emitPushFlags(codeGen &gen);
  void emitRestoreFlags(codeGen &gen, unsigned offset);
  void emitRestoreFlagsFromStackSlot(codeGen &gen);
  bool emitBTSaves(baseTramp *bt, codeGen &gen);
  bool emitBTRestores(baseTramp *bt, codeGen &gen);
  void emitStoreImm(Address addr, int imm, codeGen &gen, bool noCost);
  void emitAddSignedImm(Address addr, int imm, codeGen &gen, bool noCost);
  bool emitPush(codeGen &, Register);
  bool emitPop(codeGen &, Register);
  bool emitAdjustStackPointer(int index, codeGen &gen);
*/
