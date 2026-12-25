#include "InstructionDecoder.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace di = Dyninst::InstructionAPI;

// An Instruction that is assigned a newly decoded instruction must report that
// instruction's registers and memory, not the ones of the instruction it held
// before.  Each sequence is decoded twice: into one Instruction that is
// reassigned for every instruction, and into a new Instruction each time.
// Asking for the read and write sets before reassigning is what used to make
// the reused one keep stale implicit operands.

namespace {

  // The same bytes decode to the same instructions for x86 and x86_64.
  constexpr std::array<unsigned char, 24> buffer = {{
      0x85, 0xff,                                     // test %edi,%edi        writes the flags
      0x74, 0x0a,                                     // je                    reads the flags
      0x89, 0xc3,                                     // mov %eax,%ebx
      0x67, 0x55,                                     // push with 0x67        Dyninst gives its write a 16-bit width
      0x55,                                           // push %[e|r]bp         writes memory at the new stack pointer
      0xf3, 0xa4,                                     // rep movsb             reads and writes [e|r]cx, reads df
      0x64, 0x8b, 0x04, 0x25, 0x00, 0x00, 0x00, 0x00, // mov %fs:0x0,%eax      reads fs
      0xc3,                                           // ret
      0x2e, 0x0f, 0x1f, 0x00                          // nopl %cs:(%[e|r]ax)   reads nothing implicitly
  }};

  struct effects {
    std::string text;
    std::set<std::string> reads, writes;
    std::set<std::string> mem_reads, mem_writes;
  };

  std::set<std::string> names(std::set<di::RegisterAST::Ptr> const& regs, Dyninst::Architecture arch) {
    std::set<std::string> out;
    for(auto const& r : regs) {
      out.insert(r->format(arch));
    }
    return out;
  }

  effects effects_of(di::Instruction const& insn, Dyninst::Architecture arch) {
    effects e;
    e.text = insn.format();
    std::set<di::RegisterAST::Ptr> rd, wr;
    insn.getReadSet(rd);
    insn.getWriteSet(wr);
    e.reads = names(rd, arch);
    e.writes = names(wr, arch);
    std::set<di::Expression::Ptr> mr, mw;
    insn.getMemoryReadOperands(mr);
    insn.getMemoryWriteOperands(mw);
    for(auto const& m : mr) {
      e.mem_reads.insert(m->format(arch));
    }
    for(auto const& m : mw) {
      e.mem_writes.insert(m->format(arch));
    }
    return e;
  }

  std::string join(std::set<std::string> const& s) {
    std::string out;
    for(auto const& x : s) {
      out += x + " ";
    }
    return out;
  }

  bool run(Dyninst::Architecture arch) {
    std::clog << "Running tests for 'reused-instruction-x86' in " << Dyninst::getArchitectureName(arch)
              << " mode\n";

    std::vector<effects> reused, fresh;
    {
      di::InstructionDecoder d(buffer.data(), buffer.size(), arch);
      for(di::Instruction insn = d.decode(); insn.isValid(); insn = d.decode()) {
        reused.push_back(effects_of(insn, arch));
      }
    }
    {
      di::InstructionDecoder d(buffer.data(), buffer.size(), arch);
      for(;;) {
        di::Instruction insn = d.decode();
        if(!insn.isValid()) {
          break;
        }
        fresh.push_back(effects_of(insn, arch));
      }
    }

    bool ok = true;
    if(reused.size() != fresh.size()) {
      std::cerr << "decoded " << reused.size() << " instructions reused, " << fresh.size() << " fresh\n";
      return false;
    }
    for(std::size_t i = 0; i < fresh.size(); i++) {
      auto const& r = reused[i];
      auto const& f = fresh[i];
      if(r.reads != f.reads || r.writes != f.writes || r.mem_reads != f.mem_reads ||
         r.mem_writes != f.mem_writes) {
        std::cerr << "'" << f.text << "': reused reads {" << join(r.reads) << "} writes {" << join(r.writes)
                  << "} memory reads {" << join(r.mem_reads) << "} writes {" << join(r.mem_writes)
                  << "}; fresh reads {" << join(f.reads) << "} writes {" << join(f.writes) << "} memory reads {"
                  << join(f.mem_reads) << "} writes {" << join(f.mem_writes) << "}\n";
        ok = false;
      }
    }

    // Spot checks on the reused Instruction, independent of the fresh one.
    bool const is64 = (arch == Dyninst::Arch_x86_64);
    auto expect = [&](std::size_t i, std::set<std::string> const& regs, bool written) {
      auto const& have = written ? reused[i].writes : reused[i].reads;
      for(auto const& r : regs) {
        if(!have.count(r)) {
          std::cerr << "'" << reused[i].text << "' should " << (written ? "write " : "read ") << r << "\n";
          ok = false;
        }
      }
    };
    auto expect_not = [&](std::size_t i, std::string const& reg, bool written) {
      if((written ? reused[i].writes : reused[i].reads).count(reg)) {
        std::cerr << "'" << reused[i].text << "' should not " << (written ? "write " : "read ") << reg << "\n";
        ok = false;
      }
    };
    if(reused.size() < 9) {
      std::cerr << "decoded only " << reused.size() << " instructions\n";
      return false;
    }
    expect(1, {"%zf"}, false);                                   // je
    expect_not(2, "%zf", true);                                  // mov
    for(std::size_t i : {3, 4}) {                                // the two pushes
      if(reused[i].mem_writes.size() != 1) {
        std::cerr << "'" << reused[i].text << "' should write one memory location\n";
        ok = false;
      }
    }
    if(reused[3].mem_writes == reused[4].mem_writes) {
      std::cerr << "'" << reused[4].text << "' should not write where the 0x67-prefixed push does: {"
                << join(reused[4].mem_writes) << "}\n";
      ok = false;
    }
    expect(5, {is64 ? "%rcx" : "%ecx", "%df"}, false);           // rep movsb
    expect(5, {is64 ? "%rcx" : "%ecx"}, true);
    expect(6, {"%fs"}, false);                                   // mov %fs:...
    expect(7, {is64 ? "%rsp" : "%esp"}, true);                   // ret
    expect_not(7, "%zf", true);
    expect_not(8, "%cs", false);                                 // nop with a segment prefix
    return ok;
  }
}

int main() {
  bool ok = run(Dyninst::Arch_x86);
  if(!run(Dyninst::Arch_x86_64)) {
    ok = false;
  }
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
