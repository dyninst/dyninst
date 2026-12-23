#include "Architecture.h"
#include "Instruction.h"
#include "InstructionDecoder.h"
#include "Operand.h"

#include <cstdlib>
#include <iostream>
#include <vector>

namespace ia = Dyninst::InstructionAPI;

/*
 * Destinations the hardware also reads are decoded as read and written, and
 * an atomic writes its return register only when the return bit (GLC; SC0 on
 * gfx940/950, the same bit) is set. The machine-readable ISA marks all of
 * these destinations write-only, so the decoder generator overrides it.
 *
 * The encodings are the same on gfx908, gfx90a, gfx940 and gfx950.
 */
namespace {
  struct Expectation {
    char const *text;
    std::vector<unsigned char> bytes;
    int operand;
    bool read;
    bool written;
  };

  std::vector<Expectation> const expected{
    {"s_cmov_b64 s[4:5], s[6:7]", {0x06, 0x03, 0x84, 0xbe}, 0, true, true},
    {"s_bitset1_b32 s4, s5", {0x05, 0x1a, 0x84, 0xbe}, 0, true, true},
    {"s_addk_i32 s4, 0x10", {0x10, 0x00, 0x04, 0xb7}, 0, true, true},
    {"v_fmac_f32 v1, v2, v3", {0x02, 0x07, 0x02, 0x76}, 0, true, true},
    {"v_pk_fmac_f16 v1, v2, v3", {0x02, 0x07, 0x02, 0x78}, 0, true, true},
    {"v_writelane_b32 v1, s2, 3", {0x01, 0x00, 0x8a, 0xd2, 0x02, 0x06, 0x01, 0x00}, 0, true, true},
    {"v_swap_b32 v1, v2 (v1)", {0x02, 0xa3, 0x02, 0x7e}, 0, true, true},
    {"v_swap_b32 v1, v2 (v2)", {0x02, 0xa3, 0x02, 0x7e}, 1, true, true},
    {"global_load_short_d16_hi v1, v[2:3], off", {0x00, 0x80, 0x94, 0xdc, 0x02, 0x00, 0x7f, 0x01}, 0, true, true},
    {"buffer_atomic_add v1, off, s[0:3], 0 glc", {0x00, 0x40, 0x08, 0xe1, 0x00, 0x01, 0x00, 0x80}, 0, true, true},
    {"buffer_atomic_add v1, off, s[0:3], 0", {0x00, 0x00, 0x08, 0xe1, 0x00, 0x01, 0x00, 0x80}, 0, true, false},
    {"s_atomic_add s4, s[0:1], 0x0 glc", {0x00, 0x01, 0x0b, 0xc2, 0x00, 0x00, 0x00, 0x00}, 0, true, true},
    {"s_atomic_add s4, s[0:1], 0x0", {0x00, 0x01, 0x0a, 0xc2, 0x00, 0x00, 0x00, 0x00}, 0, true, false},
    {"global_atomic_add v0, v[2:3], v4, off glc", {0x00, 0x80, 0x09, 0xdd, 0x02, 0x04, 0x7f, 0x00}, 0, false, true},
    {"global_atomic_add v[2:3], v4, off", {0x00, 0x80, 0x08, 0xdd, 0x02, 0x04, 0x7f, 0x00}, 0, false, false},
    // plain destinations stay write-only
    {"v_add_f32 v1, v2, v3", {0x02, 0x07, 0x02, 0x02}, 0, false, true},
    {"s_mov_b64 s[4:5], s[6:7]", {0x06, 0x01, 0x84, 0xbe}, 0, false, true},
  };
}

int main()
{
  int bad{0};
  for (Dyninst::Architecture const arch : {Dyninst::Arch_amdgpu_gfx908, Dyninst::Arch_amdgpu_gfx90a,
                                           Dyninst::Arch_amdgpu_gfx940, Dyninst::Arch_amdgpu_gfx950})  {
    for (auto const& e : expected)  {
      ia::InstructionDecoder decoder(e.bytes.data(), e.bytes.size(), arch);
      ia::Instruction const insn = decoder.decode();
      std::vector<ia::Operand> const& operands = insn.getAllOperands();
      if (!insn.isValid() || static_cast<int>(operands.size()) <= e.operand)  {
        std::cerr << Dyninst::getArchitectureName(arch) << ": " << e.text << ": decoded as '" << insn.format() << "' with "
                  << operands.size() << " operands\n";
        ++bad;
        continue;
      }
      ia::Operand const& op = operands[e.operand];
      if (op.isRead() != e.read || op.isWritten() != e.written)  {
        std::cerr << Dyninst::getArchitectureName(arch) << ": " << e.text << ": operand " << op.format(arch) << " is "
                  << (op.isRead() ? "read" : "not read") << " and " << (op.isWritten() ? "written" : "not written")
                  << ", expected " << (e.read ? "read" : "not read") << " and "
                  << (e.written ? "written" : "not written") << '\n';
        ++bad;
      }
    }
  }
  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
