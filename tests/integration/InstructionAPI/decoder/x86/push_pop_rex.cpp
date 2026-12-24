#include "Architecture.h"
#include "InstructionDecoder.h"
#include "memory_tests.h"
#include "opcode_tests.h"
#include "Register.h"
#include "register_tests.h"
#include "registers/MachRegister.h"
#include "registers/register_set.h"
#include "registers/x86_64_regs.h"

#include <cstdlib>
#include <iostream>
#include <vector>

/*
 *  x86_64 REX.B decoding tests for push, pop and xchg
 *
 *  REX.B extends the register encoded in the opcode or in the ModRM byte.
 *  The other register operand of these instructions (the stack pointer,
 *  or rAX) is fixed and must not be extended (dyninst/dyninst#2725).
 */

namespace di = Dyninst::InstructionAPI;

struct rex_test {
  std::vector<unsigned char> bytes;
  di::opcode_test opcode;
  di::register_rw_test regs;
  di::mem_test mem;
};

constexpr bool reads_memory = true;
constexpr bool writes_memory = true;

static std::vector<rex_test> make_tests64();
static bool run(Dyninst::Architecture, std::vector<rex_test> const &);

int main() {
  bool ok = run(Dyninst::Arch_x86_64, make_tests64());
  return !ok ? EXIT_FAILURE : EXIT_SUCCESS;
}

bool run(Dyninst::Architecture arch, std::vector<rex_test> const &tests) {
  bool failed = false;
  int test_id = 0;
  auto sarch = Dyninst::getArchitectureName(arch);
  std::clog << "Running tests for 'push', 'pop' and 'xchg' in " << sarch << " mode\n";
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

    if(!di::verify(insn, t.regs)) {
      failed = true;
    }
    if(!di::verify(insn, t.mem)) {
      failed = true;
    }
    if(!di::verify(insn, t.opcode)) {
      failed = true;
    }

    std::clog << "\n";
  }
  return !failed;
}

std::vector<rex_test> make_tests64() {
  auto rax = Dyninst::x86_64::rax;
  auto rcx = Dyninst::x86_64::rcx;
  auto rsp = Dyninst::x86_64::rsp;
  auto r8 = Dyninst::x86_64::r8;
  auto r9 = Dyninst::x86_64::r9;
  auto r12 = Dyninst::x86_64::r12;
  auto eax = Dyninst::x86_64::eax;
  auto r9d = Dyninst::x86_64::r9d;

  using reg_set = Dyninst::register_set;

  // clang-format off
  return {
    { // pop %rax
      {0x58},
      di::opcode_test(e_pop, "pop %rax"),
      di::register_rw_test{
        reg_set{rsp},
        reg_set{rax, rsp}
      },
      di::mem_test{
        reads_memory, !writes_memory,
        di::register_rw_test{
          reg_set{rsp},
          reg_set{}
        }
      }
    },
    { // pop %r8
      {0x41, 0x58},
      di::opcode_test(e_pop, "pop %r8"),
      di::register_rw_test{
        reg_set{rsp},
        reg_set{r8, rsp}
      },
      di::mem_test{
        reads_memory, !writes_memory,
        di::register_rw_test{
          reg_set{rsp},
          reg_set{}
        }
      }
    },
    { // pop %r9
      {0x41, 0x59},
      di::opcode_test(e_pop, "pop %r9"),
      di::register_rw_test{
        reg_set{rsp},
        reg_set{r9, rsp}
      },
      di::mem_test{
        reads_memory, !writes_memory,
        di::register_rw_test{
          reg_set{rsp},
          reg_set{}
        }
      }
    },
    { // pop %r12
      {0x41, 0x5c},
      di::opcode_test(e_pop, "pop %r12"),
      di::register_rw_test{
        reg_set{rsp},
        reg_set{r12, rsp}
      },
      di::mem_test{
        reads_memory, !writes_memory,
        di::register_rw_test{
          reg_set{rsp},
          reg_set{}
        }
      }
    },
    { // pop (%r9): the register is in the ModRM byte, the stack pointer is still implicit
      {0x41, 0x8f, 0x01},
      di::opcode_test(e_pop, "pop (%r9)"),
      di::register_rw_test{
        reg_set{r9, rsp},
        reg_set{rsp}
      },
      di::mem_test{
        reads_memory, writes_memory,
        di::register_rw_test{
          reg_set{rsp},
          reg_set{r9}
        }
      }
    },
    { // push %rax
      {0x50},
      di::opcode_test(e_push, "push %rax"),
      di::register_rw_test{
        reg_set{rax, rsp},
        reg_set{rsp}
      },
      di::mem_test{
        !reads_memory, writes_memory,
        di::register_rw_test{
          reg_set{},
          reg_set{rsp}
        }
      }
    },
    { // push %r9
      {0x41, 0x51},
      di::opcode_test(e_push, "push %r9"),
      di::register_rw_test{
        reg_set{r9, rsp},
        reg_set{rsp}
      },
      di::mem_test{
        !reads_memory, writes_memory,
        di::register_rw_test{
          reg_set{},
          reg_set{rsp}
        }
      }
    },
    { // push %r12
      {0x41, 0x54},
      di::opcode_test(e_push, "push %r12"),
      di::register_rw_test{
        reg_set{r12, rsp},
        reg_set{rsp}
      },
      di::mem_test{
        !reads_memory, writes_memory,
        di::register_rw_test{
          reg_set{},
          reg_set{rsp}
        }
      }
    },
    { // push %r12, ModRM form
      {0x41, 0xff, 0xf4},
      di::opcode_test(e_push, "push %r12"),
      di::register_rw_test{
        reg_set{r12, rsp},
        reg_set{rsp}
      },
      di::mem_test{
        !reads_memory, writes_memory,
        di::register_rw_test{
          reg_set{},
          reg_set{rsp}
        }
      }
    },
    { // xchg %rax,%rcx
      {0x48, 0x91},
      di::opcode_test(e_xchg, "xchg %rax,%rcx"),
      di::register_rw_test{
        reg_set{rax, rcx},
        reg_set{rax, rcx}
      },
      di::mem_test{
        !reads_memory, !writes_memory,
        di::register_rw_test{
          reg_set{},
          reg_set{}
        }
      }
    },
    { // xchg %rax,%r9
      {0x49, 0x91},
      di::opcode_test(e_xchg, "xchg %rax,%r9"),
      di::register_rw_test{
        reg_set{rax, r9},
        reg_set{rax, r9}
      },
      di::mem_test{
        !reads_memory, !writes_memory,
        di::register_rw_test{
          reg_set{},
          reg_set{}
        }
      }
    },
    { // xchg %eax,%r9d
      {0x41, 0x91},
      di::opcode_test(e_xchg, "xchg %eax,%r9d"),
      di::register_rw_test{
        reg_set{eax, r9d},
        reg_set{eax, r9d}
      },
      di::mem_test{
        !reads_memory, !writes_memory,
        di::register_rw_test{
          reg_set{},
          reg_set{}
        }
      }
    },
  };
  // clang-format on
}
