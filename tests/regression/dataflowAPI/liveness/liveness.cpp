#include "CFG.h"
#include "CodeObject.h"
#include "Location.h"
#include "liveness.h"
#include "registers/LivenessSet.h"
#include "registers/aarch64_regs.h"
#include "registers/ppc64_regs.h"
#include "registers/x86_64_regs.h"
#include "registers/x86_regs.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

/*
 * Liveness before chosen instructions of the assembly functions in
 * x86_64_insns.c, i386_insns.c, aarch64_insns.c or ppc64_insns.c, which name
 * each instruction by its position in the function. The program's
 * architecture picks the table.
 */

namespace {

  struct Expectation {
    char const *func;
    unsigned insn;  // position in the function, from 0
    Dyninst::MachRegister reg;
    bool live;      // before the instruction
  };

  namespace x = Dyninst::x86_64;
  namespace i = Dyninst::x86;
  namespace a = Dyninst::aarch64;
  namespace p = Dyninst::ppc64;

  std::vector<Expectation> const expected_x86_64 = {
    {"liveness_int80", 4, x::rcx, true},   // int $0x80 reads ecx
    {"liveness_int80", 4, x::rbx, true},
    {"liveness_int80", 0, x::rcx, false},  // lea writes all of rcx
    {"liveness_syscall", 3, x::rdi, true},
    {"liveness_syscall", 3, x::rax, true},
    {"liveness_syscall", 3, x::rcx, false},  // syscall clobbers rcx
    {"liveness_int3", 1, x::rcx, true},
    {"liveness_partial", 1, x::rsi, true},   // movb to sil keeps the rest
    {"liveness_partial", 0, x::rsi, false},  // a 32-bit write zero-extends
    {"liveness_mmx", 0, x::mm3, true},       // a write to mm3 is part of st3
    {"liveness_mmx", 1, x::mm3, true},
    // One analyzer answers for both functions sharing a block, in this order:
    // b must not reuse what was found for a, nor overwrite it.
    {"liveness_shared_a", 3, x::r11, true},
    {"liveness_shared_b", 2, x::r11, true},
    {"liveness_shared_a", 3, x::r11, true},
  };

  std::vector<Expectation> const expected_i386 = {
    {"liveness_int80", 3, i::ecx, true},    // int $0x80 reads ecx
    {"liveness_int80", 3, i::xmm1, false},  // and no vector register
    {"liveness_int3", 2, i::xmm1, true},    // int3 reads every register
    {"liveness_int3", 2, i::zf, true},
    {"liveness_int81", 1, i::xmm1, true},   // only vector 0x80 is a system call
  };

  std::vector<Expectation> const expected_aarch64 = {
    {"liveness_svc", 2, a::x8, true},    // svc reads the system call number
    {"liveness_svc", 2, a::x2, true},    // and its arguments (x2: a return reads x0-x1)
    {"liveness_svc", 2, a::x9, false},   // and no other register
    {"liveness_brk", 1, a::x9, true},    // brk's handler gets every register
  };

  std::vector<Expectation> const expected_ppc64 = {
    {"liveness_sc", 2, p::r0, true},     // sc reads the system call number
    {"liveness_sc", 2, p::r5, true},     // and its arguments (r5: a return reads r3-r4)
    {"liveness_sc", 2, p::r9, false},    // and no other register
    {"liveness_trap", 0, p::r11, true},  // a trap's handler gets every register
    {"liveness_twi", 0, p::r11, true},   // even when the trap is conditional
  };

  std::vector<Expectation> const* expectationsFor(Dyninst::Architecture arch) {
    switch(arch) {
      case Dyninst::Arch_x86_64: return &expected_x86_64;
      case Dyninst::Arch_x86: return &expected_i386;
      case Dyninst::Arch_aarch64: return &expected_aarch64;
      case Dyninst::Arch_ppc64: return &expected_ppc64;
      default: return nullptr;
    }
  }

  using Insns = std::vector<std::pair<Dyninst::ParseAPI::Block *, std::pair<Dyninst::Address, Dyninst::InstructionAPI::Instruction>>>;

  // The function's instructions in address order, with their blocks.
  Insns instructionsOf(Dyninst::ParseAPI::Function *f) {
    std::map<Dyninst::Address, std::pair<Dyninst::ParseAPI::Block *, Dyninst::InstructionAPI::Instruction>> byAddr;
    for(auto *b : f->blocks()) {
      Dyninst::ParseAPI::Block::Insns insns;
      b->getInsns(insns);
      for(auto const &i : insns) {
        byAddr.emplace(i.first, std::make_pair(b, i.second));
      }
    }
    Insns out;
    for(auto const &i : byAddr) {
      out.push_back({i.second.first, {i.first, i.second.second}});
    }
    return out;
  }
}

int main(int argc, char **argv) {
  if(argc != 2) {
    std::fprintf(stderr, "Usage: %s <program with the liveness_* functions>\n", argv[0]);
    return EXIT_FAILURE;
  }

  auto *sts = new Dyninst::ParseAPI::SymtabCodeSource(argv[1]);
  auto *co = new Dyninst::ParseAPI::CodeObject(sts);
  co->parse();

  std::map<std::string, Dyninst::ParseAPI::Function *> funcs;
  for(auto *f : co->funcs()) {
    funcs[f->name()] = f;
  }

  auto const arch = sts->getArch();
  auto const *expected = expectationsFor(arch);
  if(!expected) {
    std::fprintf(stderr, "FAILED: no expectations for the architecture of %s\n", argv[1]);
    return EXIT_FAILURE;
  }

  LivenessAnalyzer la(arch, sts->getAddressWidth());
  auto check = [&](Expectation const &e) {
    auto const fi = funcs.find(e.func);
    if(fi == funcs.end()) {
      std::fprintf(stderr, "FAILED: no function %s\n", e.func);
      return false;
    }
    auto const insns = instructionsOf(fi->second);
    if(e.insn >= insns.size()) {
      std::fprintf(stderr, "FAILED: %s has %zu instructions, no #%u\n", e.func, insns.size(), e.insn);
      return false;
    }
    auto const &i = insns[e.insn];
    Dyninst::ParseAPI::Location loc(fi->second, Dyninst::ParseAPI::InsnLoc(i.first, i.second.first, i.second.second));
    Dyninst::LivenessSet const live = la.query(loc, LivenessAnalyzer::Before);
    if(!live.isValid() || live.getABI()->getIndex(e.reg) < 0 || live.contains(e.reg) != e.live) {
      std::fprintf(stderr, "FAILED: %s #%u (%s) %s: expected %s, got %s\n", e.func, e.insn,
                   i.second.second.format().c_str(), e.reg.name().c_str(), e.live ? "live" : "dead",
                   !live.isValid() ? "no result"
                   : live.getABI()->getIndex(e.reg) < 0 ? "untracked"
                   : live.contains(e.reg) ? "live" : "dead");
      return false;
    }
    return true;
  };

  bool ok = true;
  for(auto const &e : *expected) {
    ok = check(e) && ok;
  }

  // After clean(func) the function is analyzed again, with the same result.
  if(arch == Dyninst::Arch_x86_64 && funcs.count("liveness_shared_a")) {
    la.clean(funcs["liveness_shared_a"]);
    ok = check({"liveness_shared_a", 3, x::r11, true}) && ok;
  }
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
