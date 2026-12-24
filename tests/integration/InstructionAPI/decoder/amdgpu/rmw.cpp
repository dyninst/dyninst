#include "Architecture.h"
#include "InstructionDecoder.h"
#include "opcode_tests.h"
#include "register_tests.h"
#include "registers/AMDGPU/amdgpu_gfx908_regs.h"
#include "registers/AMDGPU/amdgpu_gfx90a_regs.h"
#include "registers/AMDGPU/amdgpu_gfx940_regs.h"
#include "registers/AMDGPU/amdgpu_gfx950_regs.h"
#include "registers/MachRegister.h"
#include "registers/register_set.h"

#include <cstdlib>
#include <iostream>
#include <vector>

/*
 *  AMD Instinct MI100/MI200/MI300 Instruction Set Architecture
 *
 *  Destinations the hardware also reads: conditional and bit-set scalar
 *  moves, the K-form scalar arithmetic, accumulators, partial writes and
 *  swaps. An atomic reads its data operand and writes its return register
 *  only when the return bit is set (GLC; SC0 on gfx940/950, the same bit).
 *
 *  The encodings are the same on gfx908, gfx90a, gfx940 and gfx950.
 */

namespace di = Dyninst::InstructionAPI;

struct rmw_test {
  std::vector<unsigned char> bytes;
  di::opcode_test opcode;
  di::register_rw_test regs;
};

// The registers and opcodes the tests use, which each architecture defines separately
struct amdgpu_names {
  Dyninst::MachRegister s0, s1, s2, s3, s4, s5, s6, s7;
  Dyninst::MachRegister v0, v1, v2, v3, v4;
  Dyninst::MachRegister scc, m0, gpumem, vmcnt, lgkmcnt;

  entryID s_cmov_b32, s_bitset1_b32, s_addk_i32, s_mov_b32;
  entryID v_fmac_f32, v_pk_fmac_f16, v_writelane_b32, v_swap_b32, v_add_f32;
  entryID global_load_short_d16_hi, buffer_load_format_d16_x, buffer_load_format_d16_hi_x;
  entryID buffer_atomic_add, s_atomic_add, global_atomic_add;
  entryID s_cmov_b64, s_mov_b64, s_bfm_b64, v_mad_u64_u32;
};

#define AMDGPU_NAMES(gen)                                                                          \
  [] {                                                                                             \
    namespace r = Dyninst::amdgpu_##gen;                                                           \
    amdgpu_names n;                                                                                \
    n.s0 = r::s0;                                                                                  \
    n.s1 = r::s1;                                                                                  \
    n.s2 = r::s2;                                                                                  \
    n.s3 = r::s3;                                                                                  \
    n.s4 = r::s4;                                                                                  \
    n.s5 = r::s5;                                                                                  \
    n.s6 = r::s6;                                                                                  \
    n.s7 = r::s7;                                                                                  \
    n.v0 = r::v0;                                                                                  \
    n.v1 = r::v1;                                                                                  \
    n.v2 = r::v2;                                                                                  \
    n.v3 = r::v3;                                                                                  \
    n.v4 = r::v4;                                                                                  \
    n.scc = r::src_scc;                                                                            \
    n.m0 = r::m0;                                                                                  \
    n.gpumem = r::gpumem;                                                                          \
    n.vmcnt = r::vmcnt;                                                                            \
    n.lgkmcnt = r::lgkmcnt;                                                                        \
    n.s_cmov_b32 = amdgpu_##gen##_op_S_CMOV_B32;                                                   \
    n.s_bitset1_b32 = amdgpu_##gen##_op_S_BITSET1_B32;                                             \
    n.s_addk_i32 = amdgpu_##gen##_op_S_ADDK_I32;                                                   \
    n.s_mov_b32 = amdgpu_##gen##_op_S_MOV_B32;                                                     \
    n.v_fmac_f32 = amdgpu_##gen##_op_V_FMAC_F32;                                                   \
    n.v_pk_fmac_f16 = amdgpu_##gen##_op_V_PK_FMAC_F16;                                             \
    n.v_writelane_b32 = amdgpu_##gen##_op_V_WRITELANE_B32;                                         \
    n.v_swap_b32 = amdgpu_##gen##_op_V_SWAP_B32;                                                   \
    n.v_add_f32 = amdgpu_##gen##_op_V_ADD_F32;                                                     \
    n.global_load_short_d16_hi = amdgpu_##gen##_op_GLOBAL_LOAD_SHORT_D16_HI;                       \
    n.buffer_load_format_d16_x = amdgpu_##gen##_op_BUFFER_LOAD_FORMAT_D16_X;                       \
    n.buffer_load_format_d16_hi_x = amdgpu_##gen##_op_BUFFER_LOAD_FORMAT_D16_HI_X;                 \
    n.buffer_atomic_add = amdgpu_##gen##_op_BUFFER_ATOMIC_ADD;                                     \
    n.s_atomic_add = amdgpu_##gen##_op_S_ATOMIC_ADD;                                               \
    n.global_atomic_add = amdgpu_##gen##_op_GLOBAL_ATOMIC_ADD;                                     \
    n.s_cmov_b64 = amdgpu_##gen##_op_S_CMOV_B64;                                                   \
    n.s_mov_b64 = amdgpu_##gen##_op_S_MOV_B64;                                                     \
    n.s_bfm_b64 = amdgpu_##gen##_op_S_BFM_B64;                                                     \
    n.v_mad_u64_u32 = amdgpu_##gen##_op_V_MAD_U64_U32;                                             \
    return n;                                                                                      \
  }()

static std::vector<rmw_test> make_tests(amdgpu_names const &);
static bool run(Dyninst::Architecture, std::vector<rmw_test> const &);

int main() {
  bool ok = run(Dyninst::Arch_amdgpu_gfx908, make_tests(AMDGPU_NAMES(gfx908)));

  if(!run(Dyninst::Arch_amdgpu_gfx90a, make_tests(AMDGPU_NAMES(gfx90a)))) {
    ok = false;
  }
  if(!run(Dyninst::Arch_amdgpu_gfx940, make_tests(AMDGPU_NAMES(gfx940)))) {
    ok = false;
  }
  if(!run(Dyninst::Arch_amdgpu_gfx950, make_tests(AMDGPU_NAMES(gfx950)))) {
    ok = false;
  }
  return !ok ? EXIT_FAILURE : EXIT_SUCCESS;
}

bool run(Dyninst::Architecture arch, std::vector<rmw_test> const &tests) {
  bool failed = false;
  int test_id = 0;
  auto sarch = Dyninst::getArchitectureName(arch);
  std::clog << "Running tests for 'rmw' in " << sarch << " mode\n";
  for(auto const &t : tests) {
    test_id++;
    di::InstructionDecoder d(t.bytes.data(), t.bytes.size(), arch);
    auto insn = d.decode();
    if(!insn.isValid()) {
      std::cerr << "Failed to decode " << sarch << " test " << test_id << '\n';
      failed = true;
      continue;
    }

    std::clog << "Verifying '" << insn.format() << "'\n";

    if(!di::verify(insn, t.opcode)) {
      failed = true;
    }
    if(!di::verify(insn, t.regs)) {
      failed = true;
    }
  }
  return !failed;
}

std::vector<rmw_test> make_tests(amdgpu_names const &n) {
  using reg_set = Dyninst::register_set;

  // clang-format off
  return {
    // --- Scalar destinations that are also read ---
    { // s_cmov_b32 s4, s6
      {0x06, 0x02, 0x84, 0xbe},
      di::opcode_test{n.s_cmov_b32, "S_CMOV_B32 s4, s6"},
      di::register_rw_test{ reg_set{n.s4, n.s6, n.scc}, reg_set{n.s4} }
    },
    { // s_cmov_b64 s[4:5], s[6:7]
      {0x06, 0x03, 0x84, 0xbe},
      di::opcode_test{n.s_cmov_b64, "S_CMOV_B64 S[4:5], S[6:7]"},
      di::register_rw_test{ reg_set{n.s4, n.s5, n.s6, n.s7, n.scc}, reg_set{n.s4, n.s5} }
    },
    { // s_bitset1_b32 s4, s5
      {0x05, 0x1a, 0x84, 0xbe},
      di::opcode_test{n.s_bitset1_b32, "S_BITSET1_B32 s4, s5"},
      di::register_rw_test{ reg_set{n.s4, n.s5}, reg_set{n.s4} }
    },
    { // s_addk_i32 s4, 0x10
      {0x10, 0x00, 0x04, 0xb7},
      di::opcode_test{n.s_addk_i32, "S_ADDK_I32 s4, 0x10"},
      di::register_rw_test{ reg_set{n.s4}, reg_set{n.s4, n.scc} }
    },

    // --- Vector destinations that are also read ---
    { // v_fmac_f32 v1, v2, v3
      {0x02, 0x07, 0x02, 0x76},
      di::opcode_test{n.v_fmac_f32, "V_FMAC_F32 v1, v2, v3"},
      di::register_rw_test{ reg_set{n.v1, n.v2, n.v3}, reg_set{n.v1} }
    },
    { // v_pk_fmac_f16 v1, v2, v3
      {0x02, 0x07, 0x02, 0x78},
      di::opcode_test{n.v_pk_fmac_f16, "V_PK_FMAC_F16 v1, v2, v3"},
      di::register_rw_test{ reg_set{n.v1, n.v2, n.v3}, reg_set{n.v1} }
    },
    { // v_writelane_b32 v1, s2, 3
      {0x01, 0x00, 0x8a, 0xd2, 0x02, 0x06, 0x01, 0x00},
      di::opcode_test{n.v_writelane_b32, "V_WRITELANE_B32 v1, s2, 0x3"},
      di::register_rw_test{ reg_set{n.v1, n.s2}, reg_set{n.v1} }
    },
    { // v_swap_b32 v1, v2
      {0x02, 0xa3, 0x02, 0x7e},
      di::opcode_test{n.v_swap_b32, "V_SWAP_B32 v1, v2"},
      di::register_rw_test{ reg_set{n.v1, n.v2}, reg_set{n.v1, n.v2} }
    },
    { // global_load_short_d16_hi v1, v[2:3], off
      {0x00, 0x80, 0x94, 0xdc, 0x02, 0x00, 0x7f, 0x01},
      di::opcode_test{n.global_load_short_d16_hi, "GLOBAL_LOAD_SHORT_D16_HI v1, V[2:3]"},
      di::register_rw_test{
        reg_set{n.v1, n.v2, n.v3, n.m0, n.gpumem, n.vmcnt, n.lgkmcnt},
        reg_set{n.v1, n.vmcnt, n.lgkmcnt}
      }
    },
    { // buffer_load_format_d16_x v1, off, s[0:3], 0
      {0x00, 0x00, 0x20, 0xe0, 0x00, 0x01, 0x00, 0x80},
      di::opcode_test{n.buffer_load_format_d16_x, "BUFFER_LOAD_FORMAT_D16_X v1, S[0:3], 0x0"},
      di::register_rw_test{
        reg_set{n.v1, n.s0, n.s1, n.s2, n.s3, n.gpumem, n.vmcnt},
        reg_set{n.v1, n.vmcnt}
      }
    },
    { // buffer_load_format_d16_hi_x v1, off, s[0:3], 0
      {0x00, 0x00, 0x98, 0xe0, 0x00, 0x01, 0x00, 0x80},
      di::opcode_test{n.buffer_load_format_d16_hi_x, "BUFFER_LOAD_FORMAT_D16_HI_X v1, S[0:3], 0x0"},
      di::register_rw_test{
        reg_set{n.v1, n.s0, n.s1, n.s2, n.s3, n.gpumem, n.vmcnt},
        reg_set{n.v1, n.vmcnt}
      }
    },

    // --- Atomics: the data register is returned only with GLC/SC0 ---
    { // buffer_atomic_add v1, off, s[0:3], 0 glc
      {0x00, 0x40, 0x08, 0xe1, 0x00, 0x01, 0x00, 0x80},
      di::opcode_test{n.buffer_atomic_add, "BUFFER_ATOMIC_ADD v1, S[0:3], 0x0"},
      di::register_rw_test{
        reg_set{n.v1, n.s0, n.s1, n.s2, n.s3, n.gpumem, n.vmcnt},
        reg_set{n.v1, n.gpumem, n.vmcnt}
      }
    },
    { // buffer_atomic_add v1, off, s[0:3], 0
      {0x00, 0x00, 0x08, 0xe1, 0x00, 0x01, 0x00, 0x80},
      di::opcode_test{n.buffer_atomic_add, "BUFFER_ATOMIC_ADD v1, S[0:3], 0x0"},
      di::register_rw_test{
        reg_set{n.v1, n.s0, n.s1, n.s2, n.s3, n.gpumem, n.vmcnt},
        reg_set{n.gpumem, n.vmcnt}
      }
    },
    { // s_atomic_add s4, s[0:1], 0x0 glc
      {0x00, 0x01, 0x0b, 0xc2, 0x00, 0x00, 0x00, 0x00},
      di::opcode_test{n.s_atomic_add, "S_ATOMIC_ADD s4, S[0:1], 0x0"},
      di::register_rw_test{ reg_set{n.s4, n.s0, n.s1, n.lgkmcnt}, reg_set{n.s4, n.lgkmcnt} }
    },
    { // s_atomic_add s4, s[0:1], 0x0
      {0x00, 0x01, 0x0a, 0xc2, 0x00, 0x00, 0x00, 0x00},
      di::opcode_test{n.s_atomic_add, "S_ATOMIC_ADD s4, S[0:1], 0x0"},
      di::register_rw_test{ reg_set{n.s4, n.s0, n.s1, n.lgkmcnt}, reg_set{n.lgkmcnt} }
    },
    { // global_atomic_add v0, v[2:3], v4, off glc
      {0x00, 0x80, 0x09, 0xdd, 0x02, 0x04, 0x7f, 0x00},
      di::opcode_test{n.global_atomic_add, "GLOBAL_ATOMIC_ADD v0, V[2:3], v4"},
      di::register_rw_test{
        reg_set{n.v2, n.v3, n.v4, n.m0, n.gpumem, n.vmcnt, n.lgkmcnt},
        reg_set{n.v0, n.gpumem, n.vmcnt, n.lgkmcnt}
      }
    },
    { // global_atomic_add v[2:3], v4, off
      {0x00, 0x80, 0x08, 0xdd, 0x02, 0x04, 0x7f, 0x00},
      di::opcode_test{n.global_atomic_add, "GLOBAL_ATOMIC_ADD v0, V[2:3], v4"},
      di::register_rw_test{
        reg_set{n.v2, n.v3, n.v4, n.m0, n.gpumem, n.vmcnt, n.lgkmcnt},
        reg_set{n.gpumem, n.vmcnt, n.lgkmcnt}
      }
    },

    // --- Plain destinations stay write-only ---
    { // v_add_f32 v1, v2, v3
      {0x02, 0x07, 0x02, 0x02},
      di::opcode_test{n.v_add_f32, "V_ADD_F32 v1, v2, v3"},
      di::register_rw_test{ reg_set{n.v2, n.v3}, reg_set{n.v1} }
    },
    { // s_mov_b32 s4, s5
      {0x05, 0x00, 0x84, 0xbe},
      di::opcode_test{n.s_mov_b32, "S_MOV_B32 s4, s5"},
      di::register_rw_test{ reg_set{n.s5}, reg_set{n.s4} }
    },
    { // s_mov_b64 s[4:5], s[6:7]
      {0x06, 0x01, 0x84, 0xbe},
      di::opcode_test{n.s_mov_b64, "S_MOV_B64 S[4:5], S[6:7]"},
      di::register_rw_test{ reg_set{n.s6, n.s7}, reg_set{n.s4, n.s5} }
    },

    // --- Plain destinations that share one register with a source: only that one is read ---
    { // s_bfm_b64 s[4:5], s4, s6
      {0x04, 0x06, 0x84, 0x91},
      di::opcode_test{n.s_bfm_b64, "S_BFM_B64 S[4:5], s4, s6"},
      di::register_rw_test{ reg_set{n.s4, n.s6}, reg_set{n.s4, n.s5} }
    },
    { // v_mad_u64_u32 v[2:3], s[4:5], v2, v4, v[0:1]
      {0x02, 0x04, 0xe8, 0xd1, 0x02, 0x09, 0x02, 0x04},
      di::opcode_test{n.v_mad_u64_u32, "V_MAD_U64_U32 V[2:3], S[4:5], v2, v4, V[0:1]"},
      di::register_rw_test{
        reg_set{n.v2, n.v4, n.v0, n.v1},
        reg_set{n.v2, n.v3, n.s4, n.s5}
      }
    },
  };
  // clang-format on
}
