#include "CFG.h"
#include "CodeObject.h"
#include "ThunkData.h"
#include "memory_code_source.h"

#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <vector>

/*
 * ReachFact, which the jump-table analysis uses to tell whether a get-PC thunk's
 * value reaches a block, stays inside the function: it does not follow calls,
 * returns or tail calls. A tail call leaves the function like a call, so a thunk
 * value in one function must not reach the blocks of the function it tail-calls,
 * nor the reverse.
 */

namespace {
  namespace pa = Dyninst::ParseAPI;
  namespace mcs = memory_code_source;
  using Dyninst::Address;

  pa::Block *block_at(pa::CodeObject &co, mcs::Source &src, Address a) {
    return co.findBlockByEntry(src.region(), a);
  }

  std::set<Address> starts(std::set<pa::Block *> const &blocks) {
    std::set<Address> s;
    for(auto *b : blocks) {
      s.insert(b->start());
    }
    return s;
  }

  bool expect(std::string const &what, std::set<Address> const &got, std::set<Address> const &want) {
    if(got == want) {
      return true;
    }
    std::cerr << what << ":\n  expected:";
    for(auto a : want) std::cerr << " 0x" << std::hex << a;
    std::cerr << "\n  got:     ";
    for(auto a : got) std::cerr << " 0x" << std::hex << a;
    std::cerr << std::dec << "\n";
    return false;
  }
}

int main() {
  // clang-format off
  std::vector<mcs::Insn> insns{
    // f_calls
    {0x000, {0xe8, 0x3b, 0x01, 0x00, 0x00}},        // call f_leaf
    {0x005, {0xc3}},                                // ret
    // f_tail
    {0x080, {0x85, 0xff}},                          // test %edi, %edi
    {0x082, {0x0f, 0x84, 0xb8, 0x00, 0x00, 0x00}},  // je f_leaf     (conditional tail call)
    {0x088, {0xe9, 0xb3, 0x00, 0x00, 0x00}},        // jmp f_leaf    (tail call)
    // f_leaf
    {0x140, {0x31, 0xc0}},                          // xor %eax, %eax
    {0x142, {0xc3}},                                // ret
  };
  // clang-format on
  std::vector<mcs::Func> funcs{{0x000, "f_calls"}, {0x080, "f_tail"}, {0x140, "f_leaf"}};

  auto *src = new mcs::Source(Dyninst::Arch_x86_64, insns, funcs);
  auto *co = new pa::CodeObject(src);
  co->parse();

  bool ok = true;
  pa::Block *tail_entry = block_at(*co, *src, 0x080);
  pa::Block *leaf_entry = block_at(*co, *src, 0x140);
  if(!tail_entry || !leaf_entry) {
    std::cerr << "f_tail or f_leaf has no entry block\n";
    ok = false;
  } else {
    // Pretend each entry block holds a thunk.
    ThunkData thunks;
    thunks[0x080] = ThunkInfo{Dyninst::MachRegister(), 0, tail_entry};
    thunks[0x140] = ThunkInfo{Dyninst::MachRegister(), 0, leaf_entry};
    ReachFact rf(thunks);

    // From f_tail's entry, only f_tail's other block: not f_leaf through the tail calls.
    ok = expect("blocks reached from f_tail's thunk", starts(rf.thunk_outs[tail_entry]), {0x088}) && ok;
    ok = expect("blocks reaching f_tail's thunk", starts(rf.thunk_ins[tail_entry]), {0x080}) && ok;
    // Into f_leaf, nothing from f_tail (tail calls) or f_calls (a call).
    ok = expect("blocks reaching f_leaf's thunk", starts(rf.thunk_ins[leaf_entry]), {0x140}) && ok;
    ok = expect("blocks reached from f_leaf's thunk", starts(rf.thunk_outs[leaf_entry]), {}) && ok;
  }

  delete co;
  delete src;
  std::cerr << (ok ? "ok" : "FAILED") << "\n";
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
