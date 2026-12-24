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
 *  Memory and the PC are each named by one register, whatever the width of
 *  the access: dsmem for LDS, gpumem for global memory and pc_all for the
 *  48-bit program counter.
 *
 *  The encodings are the same on gfx908, gfx90a, gfx940 and gfx950.
 */

namespace di = Dyninst::InstructionAPI;

struct placeholder_test {
  std::vector<unsigned char> bytes;
  di::opcode_test opcode;
  di::register_rw_test regs;
};

// The registers and opcodes the tests use, which each architecture defines separately
struct amdgpu_names {
  Dyninst::MachRegister s0, s1, s2, s3, s4, s5;
  Dyninst::MachRegister v0, v1, v2, v3, v4;
  Dyninst::MachRegister dsmem, gpumem, pc, vmcnt, lgkmcnt;

  entryID s_load_dword, s_load_dwordx2, s_load_dwordx4;
  entryID ds_read_b32, ds_read_b64, ds_read_b128, ds_write_b64;
  entryID buffer_load_dwordx4, buffer_store_dwordx2;
  entryID s_getpc_b64, s_setpc_b64, s_swappc_b64;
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
    n.v0 = r::v0;                                                                                  \
    n.v1 = r::v1;                                                                                  \
    n.v2 = r::v2;                                                                                  \
    n.v3 = r::v3;                                                                                  \
    n.v4 = r::v4;                                                                                  \
    n.dsmem = r::dsmem;                                                                            \
    n.gpumem = r::gpumem;                                                                          \
    n.pc = r::pc_all;                                                                              \
    n.vmcnt = r::vmcnt;                                                                            \
    n.lgkmcnt = r::lgkmcnt;                                                                        \
    n.s_load_dword = amdgpu_##gen##_op_S_LOAD_DWORD;                                               \
    n.s_load_dwordx2 = amdgpu_##gen##_op_S_LOAD_DWORDX2;                                           \
    n.s_load_dwordx4 = amdgpu_##gen##_op_S_LOAD_DWORDX4;                                           \
    n.ds_read_b32 = amdgpu_##gen##_op_DS_READ_B32;                                                 \
    n.ds_read_b64 = amdgpu_##gen##_op_DS_READ_B64;                                                 \
    n.ds_read_b128 = amdgpu_##gen##_op_DS_READ_B128;                                               \
    n.ds_write_b64 = amdgpu_##gen##_op_DS_WRITE_B64;                                               \
    n.buffer_load_dwordx4 = amdgpu_##gen##_op_BUFFER_LOAD_DWORDX4;                                 \
    n.buffer_store_dwordx2 = amdgpu_##gen##_op_BUFFER_STORE_DWORDX2;                               \
    n.s_getpc_b64 = amdgpu_##gen##_op_S_GETPC_B64;                                                 \
    n.s_setpc_b64 = amdgpu_##gen##_op_S_SETPC_B64;                                                 \
    n.s_swappc_b64 = amdgpu_##gen##_op_S_SWAPPC_B64;                                               \
    return n;                                                                                      \
  }()

static std::vector<placeholder_test> make_tests(amdgpu_names const &);
static bool run(Dyninst::Architecture, std::vector<placeholder_test> const &);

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

bool run(Dyninst::Architecture arch, std::vector<placeholder_test> const &tests) {
  bool failed = false;
  int test_id = 0;
  auto sarch = Dyninst::getArchitectureName(arch);
  std::clog << "Running tests for 'placeholder' in " << sarch << " mode\n";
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

std::vector<placeholder_test> make_tests(amdgpu_names const &n) {
  using reg_set = Dyninst::register_set;

  // clang-format off
  return {
    // --- Scalar memory ---
    { // s_load_dword s0, s[4:5], 0x0
      {0x02, 0x00, 0x02, 0xc0, 0x00, 0x00, 0x00, 0x00},
      di::opcode_test{n.s_load_dword, "S_LOAD_DWORD s0, S[4:5], 0x0"},
      di::register_rw_test{ reg_set{n.s4, n.s5, n.gpumem, n.lgkmcnt}, reg_set{n.s0, n.lgkmcnt} }
    },
    { // s_load_dwordx2 s[0:1], s[4:5], 0x0
      {0x02, 0x00, 0x06, 0xc0, 0x00, 0x00, 0x00, 0x00},
      di::opcode_test{n.s_load_dwordx2, "S_LOAD_DWORDX2 S[0:1], S[4:5], 0x0"},
      di::register_rw_test{ reg_set{n.s4, n.s5, n.gpumem, n.lgkmcnt}, reg_set{n.s0, n.s1, n.lgkmcnt} }
    },
    { // s_load_dwordx4 s[0:3], s[4:5], 0x0
      {0x02, 0x00, 0x0a, 0xc0, 0x00, 0x00, 0x00, 0x00},
      di::opcode_test{n.s_load_dwordx4, "S_LOAD_DWORDX4 S[0:3], S[4:5], 0x0"},
      di::register_rw_test{
        reg_set{n.s4, n.s5, n.gpumem, n.lgkmcnt},
        reg_set{n.s0, n.s1, n.s2, n.s3, n.lgkmcnt}
      }
    },

    // --- LDS ---
    { // ds_read_b32 v0, v4
      {0x00, 0x00, 0x6c, 0xd8, 0x04, 0x00, 0x00, 0x00},
      di::opcode_test{n.ds_read_b32, "DS_READ_B32 v0, v4"},
      di::register_rw_test{ reg_set{n.v4, n.dsmem}, reg_set{n.v0} }
    },
    { // ds_read_b64 v[0:1], v4
      {0x00, 0x00, 0xec, 0xd8, 0x04, 0x00, 0x00, 0x00},
      di::opcode_test{n.ds_read_b64, "DS_READ_B64 V[0:1], v4"},
      di::register_rw_test{ reg_set{n.v4, n.dsmem}, reg_set{n.v0, n.v1} }
    },
    { // ds_read_b128 v[0:3], v4
      {0x00, 0x00, 0xfe, 0xd9, 0x04, 0x00, 0x00, 0x00},
      di::opcode_test{n.ds_read_b128, "DS_READ_B128 V[0:3], v4"},
      di::register_rw_test{ reg_set{n.v4, n.dsmem}, reg_set{n.v0, n.v1, n.v2, n.v3} }
    },
    { // ds_write_b64 v4, v[0:1]
      {0x00, 0x00, 0x9a, 0xd8, 0x04, 0x00, 0x00, 0x00},
      di::opcode_test{n.ds_write_b64, "DS_WRITE_B64 v4, V[0:1]"},
      di::register_rw_test{ reg_set{n.v4, n.v0, n.v1}, reg_set{n.dsmem} }
    },

    // --- Buffer memory ---
    { // buffer_load_dwordx4 v[0:3], off, s[0:3], 0
      {0x00, 0x00, 0x5c, 0xe0, 0x00, 0x00, 0x00, 0x80},
      di::opcode_test{n.buffer_load_dwordx4, "BUFFER_LOAD_DWORDX4 V[0:3], S[0:3], 0x0"},
      di::register_rw_test{
        reg_set{n.s0, n.s1, n.s2, n.s3, n.gpumem, n.vmcnt},
        reg_set{n.v0, n.v1, n.v2, n.v3, n.vmcnt}
      }
    },
    { // buffer_store_dwordx2 v[0:1], off, s[0:3], 0
      {0x00, 0x00, 0x74, 0xe0, 0x00, 0x00, 0x00, 0x80},
      di::opcode_test{n.buffer_store_dwordx2, "BUFFER_STORE_DWORDX2 V[0:1], S[0:3], 0x0"},
      di::register_rw_test{
        reg_set{n.v0, n.v1, n.s0, n.s1, n.s2, n.s3, n.vmcnt},
        reg_set{n.gpumem, n.vmcnt}
      }
    },

    // --- The 64-bit PC ---
    { // s_getpc_b64 s[0:1]
      {0x00, 0x1c, 0x80, 0xbe},
      di::opcode_test{n.s_getpc_b64, "S_GETPC_B64 S[0:1]"},
      di::register_rw_test{ reg_set{n.pc}, reg_set{n.s0, n.s1} }
    },
    { // s_setpc_b64 s[0:1]
      {0x00, 0x1d, 0x80, 0xbe},
      di::opcode_test{n.s_setpc_b64, "S_SETPC_B64 S[0:1]"},
      di::register_rw_test{ reg_set{n.s0, n.s1}, reg_set{n.pc} }
    },
    { // s_swappc_b64 s[0:1], s[2:3]
      {0x02, 0x1e, 0x80, 0xbe},
      di::opcode_test{n.s_swappc_b64, "S_SWAPPC_B64 S[0:1], S[2:3]"},
      di::register_rw_test{ reg_set{n.s2, n.s3, n.pc}, reg_set{n.s0, n.s1, n.pc} }
    },
  };
  // clang-format on
}
