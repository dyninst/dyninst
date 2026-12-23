#include "Architecture.h"
#include "InstructionDecoder.h"
#include "Register.h"
#include "register_tests.h"
#include "registers/MachRegister.h"
#include "registers/register_set.h"
#include "registers/x86_64_regs.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

/*
 *  x86_64 REX.B register-in-opcode decoding tests
 *
 *  push, pop and xchg with rAX encode a register in the low bits of the
 *  opcode, extended by REX.B. The other register operand of these
 *  instructions (the stack pointer, or rAX) is fixed and must not be
 *  extended (dyninst/dyninst#2725).
 */

namespace di = Dyninst::InstructionAPI;

int main() {
  constexpr auto num_tests = 10;

  // clang-format off
  constexpr std::array<const uint8_t, 18> buffer = {{
      0x58,             // pop %rax
      0x41, 0x58,       // pop %r8
      0x41, 0x59,       // pop %r9
      0x41, 0x5c,       // pop %r12
      0x50,             // push %rax
      0x41, 0x51,       // push %r9
      0x41, 0x54,       // push %r12
      0x48, 0x91,       // xchg %rcx, %rax
      0x49, 0x91,       // xchg %r9, %rax
      0x41, 0x91,       // xchg %r9d, %eax
  }};
  // clang-format on

  std::vector<di::Instruction> decodedInsns;
  decodedInsns.reserve(num_tests);

  di::InstructionDecoder d(buffer.data(), buffer.size(), Dyninst::Arch_x86_64);
  for(int idx = 0; idx < num_tests; idx++) {
    di::Instruction insn = d.decode();
    if(!insn.isValid()) {
      std::cerr << "Failed to decode x86_64 test " << (idx + 1) << '\n';
      return EXIT_FAILURE;
    }
    decodedInsns.push_back(insn);
  }

  auto rax = Dyninst::x86_64::rax;
  auto rcx = Dyninst::x86_64::rcx;
  auto rsp = Dyninst::x86_64::rsp;
  auto r8 = Dyninst::x86_64::r8;
  auto r9 = Dyninst::x86_64::r9;
  auto r12 = Dyninst::x86_64::r12;
  auto eax = Dyninst::x86_64::eax;
  auto r9d = Dyninst::x86_64::r9d;

  using reg_set = Dyninst::register_set;

  std::vector<reg_set> expectedRead, expectedWritten;

  // pop %rax
  expectedRead.push_back(reg_set{rsp});
  expectedWritten.push_back(reg_set{rax, rsp});

  // pop %r8
  expectedRead.push_back(reg_set{rsp});
  expectedWritten.push_back(reg_set{r8, rsp});

  // pop %r9
  expectedRead.push_back(reg_set{rsp});
  expectedWritten.push_back(reg_set{r9, rsp});

  // pop %r12
  expectedRead.push_back(reg_set{rsp});
  expectedWritten.push_back(reg_set{r12, rsp});

  // push %rax
  expectedRead.push_back(reg_set{rax, rsp});
  expectedWritten.push_back(reg_set{rsp});

  // push %r9
  expectedRead.push_back(reg_set{r9, rsp});
  expectedWritten.push_back(reg_set{rsp});

  // push %r12
  expectedRead.push_back(reg_set{r12, rsp});
  expectedWritten.push_back(reg_set{rsp});

  // xchg %rcx, %rax
  expectedRead.push_back(reg_set{rcx, rax});
  expectedWritten.push_back(reg_set{rcx, rax});

  // xchg %r9, %rax
  expectedRead.push_back(reg_set{r9, rax});
  expectedWritten.push_back(reg_set{r9, rax});

  // xchg %r9d, %eax
  expectedRead.push_back(reg_set{r9d, eax});
  expectedWritten.push_back(reg_set{r9d, eax});

  if(expectedRead.size() != expectedWritten.size()) {
    std::cerr << "FATAL: expectedRead.size() != expectedWritten.size()\n";
    return EXIT_FAILURE;
  }

  if(expectedRead.size() != decodedInsns.size()) {
    std::cerr << "FATAL: expectedRead.size() != decodedInsns.size()\n";
    return EXIT_FAILURE;
  }

  bool failed = false;
  for(size_t i = 0; i < decodedInsns.size(); i++) {
    auto const &insn = decodedInsns[i];

    std::clog << "Verifying '" << insn.format() << "'\n";

    if(!di::verify(insn, di::register_rw_test{expectedRead[i], expectedWritten[i]})) {
      failed = true;
    }
  }

  return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
