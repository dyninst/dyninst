#include "Instruction.h"
#include "InstructionDecoder.h"
#include "Operation_impl.h"
#include "Register.h"
#include "entryIDs.h"
#include "registers/aarch64_regs.h"
#include "registers/x86_64_regs.h"

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <set>

namespace ia = Dyninst::InstructionAPI;

/*
 * The contract for an unknown-instruction callback (see InstructionDecoder.h):
 * an instruction it returns with entry ID e_undecoded counts as reading and
 * writing every register but the PC, on every architecture, and both decode()
 * overloads use the callback.
 */
namespace {
  bool has_base(std::set<ia::RegisterAST::Ptr> const& regs, Dyninst::MachRegister reg)
  {
    for (auto const& r : regs)  {
      if (r->getID().getBaseRegister() == reg.getBaseRegister())  {
        return true;
      }
    }
    return false;
  }

  int check_undecoded(Dyninst::Architecture arch, Dyninst::MachRegister gpr, Dyninst::MachRegister sp,
                      Dyninst::MachRegister pc)
  {
    unsigned char const bytes[4]{};
    ia::Instruction const insn{ia::Operation{e_undecoded, "probe", arch}, sizeof(bytes), bytes, arch};
    std::set<ia::RegisterAST::Ptr> reads{};
    std::set<ia::RegisterAST::Ptr> writes{};
    insn.getReadSet(reads);
    insn.getWriteSet(writes);
    int bad{0};
    if (!insn.isValid())  {
      std::cerr << "e_undecoded is not valid on " << arch << '\n';
      ++bad;
    }
    for (Dyninst::MachRegister const r : {gpr, sp})  {
      if (!has_base(reads, r) || !has_base(writes, r))  {
        std::cerr << "e_undecoded does not read and write " << r.name() << '\n';
        ++bad;
      }
    }
    if (has_base(reads, pc) || has_base(writes, pc))  {
      std::cerr << "e_undecoded reads or writes " << pc.name() << '\n';
      ++bad;
    }
    return bad;
  }

  // vpslld $4,(%rax),%xmm1 (VEX), which is not an instruction because the form takes only a
  // register operand, so InstructionAPI does not decode it; and a ret.
  unsigned char const invalid_ret[]{0xc5, 0xf1, 0x72, 0x30, 0x04, 0xc3};
  constexpr std::size_t invalid_size{sizeof(invalid_ret) - 1};

  ia::Instruction user_callback(ia::InstructionDecoder::buffer b)
  {
    if (static_cast<std::size_t>(b.end - b.start) < invalid_size || b.start[0] != 0xc5)  {
      return ia::Instruction{};
    }
    return ia::Instruction{ia::Operation{e_undecoded, "invalid", Dyninst::Arch_x86_64}, invalid_size, b.start,
                           Dyninst::Arch_x86_64};
  }
}

int main()
{
  int bad{0};
  bad += check_undecoded(Dyninst::Arch_x86_64, Dyninst::x86_64::rax, Dyninst::x86_64::rsp, Dyninst::x86_64::rip);
  bad += check_undecoded(Dyninst::Arch_aarch64, Dyninst::aarch64::x0, Dyninst::aarch64::sp, Dyninst::aarch64::pc);

  // Building the register sets must work on every architecture: each register has to fit in a
  // RegisterAST.
  for (Dyninst::Architecture const arch :
       {Dyninst::Arch_x86, Dyninst::Arch_x86_64, Dyninst::Arch_aarch64, Dyninst::Arch_ppc32, Dyninst::Arch_ppc64,
        Dyninst::Arch_riscv64, Dyninst::Arch_cuda, Dyninst::Arch_intelGen9, Dyninst::Arch_amdgpu_gfx908,
        Dyninst::Arch_amdgpu_gfx90a, Dyninst::Arch_amdgpu_gfx940, Dyninst::Arch_amdgpu_gfx950})  {
    unsigned char const bytes[4]{};
    ia::Instruction const insn{ia::Operation{e_undecoded, "probe", arch}, sizeof(bytes), bytes, arch};
    std::set<ia::RegisterAST::Ptr> reads{};
    insn.getReadSet(reads);
  }

  // A user callback replaces the built-in one, and both decode() overloads use it.
  auto const saved = ia::InstructionDecoder::unknown_instruction::unregister_callback();
  ia::InstructionDecoder::unknown_instruction::register_callback(user_callback);
  {
    ia::InstructionDecoder dec{invalid_ret, sizeof(invalid_ret), Dyninst::Arch_x86_64};
    ia::Instruction const first{dec.decode()};
    ia::Instruction const second{dec.decode()};
    if (first.getOperation().getID() != e_undecoded || first.size() != invalid_size || second.size() != 1)  {
      std::cerr << "decode() did not step over the callback's instruction to the ret\n";
      ++bad;
    }
    ia::Instruction const at{dec.decode(invalid_ret)};
    if (at.getOperation().getID() != e_undecoded || at.size() != invalid_size)  {
      std::cerr << "decode(const unsigned char*) did not use the callback\n";
      ++bad;
    }
  }
  ia::InstructionDecoder::unknown_instruction::register_callback(saved);

  return bad == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
