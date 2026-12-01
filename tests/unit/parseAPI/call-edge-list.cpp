#include "CFG.h"
#include "CodeObject.h"
#include "memory_code_source.h"

#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <vector>

/*
 * Function::callEdges() holds a function's call sites: calls, system calls and
 * tail calls. Edge::uninstall takes an edge out of the CFG, and must also take
 * it out of the callEdges() of its source functions, whose cache is not
 * rebuilt. Otherwise callEdges() keeps an edge that is no longer in the CFG,
 * and once the edge is destroyed, a freed pointer.
 *
 * The pointers in callEdges() are compared, never dereferenced.
 */

namespace {
  namespace pa = Dyninst::ParseAPI;
  namespace mcs = memory_code_source;
  using Dyninst::Address;

  // clang-format off
  std::vector<mcs::Insn> const insns{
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
  std::vector<mcs::Func> const funcs{{0x000, "f_calls"}, {0x080, "f_tail"}, {0x140, "f_leaf"}};

  // The out-edges of f's blocks that are call sites.
  std::set<pa::Edge *> call_sites_in_cfg(pa::Function *f) {
    std::set<pa::Edge *> s;
    for(auto *b : f->blocks()) {
      for(auto *e : b->targets()) {
        if(e->isCall() || e->isSyscall() || e->isTailCall()) {
          s.insert(e);
        }
      }
    }
    return s;
  }

  bool check(std::string const &what, pa::Function *f, std::size_t want) {
    auto const &listed = f->callEdges();
    std::set<pa::Edge *> got(listed.begin(), listed.end());
    auto const in_cfg = call_sites_in_cfg(f);
    bool ok = true;
    if(got != in_cfg) {
      std::cerr << what << ": " << f->name() << "'s callEdges() has " << got.size() << " edges, its blocks have "
                << in_cfg.size() << " call sites\n";
      ok = false;
    }
    if(in_cfg.size() != want) {
      std::cerr << what << ": " << f->name() << " has " << in_cfg.size() << " call sites, expected " << want << "\n";
      ok = false;
    }
    return ok;
  }

  pa::Edge *out_edge_from(pa::Function *f, Address last_insn) {
    for(auto *e : f->callEdges()) {
      if(e->src()->lastInsnAddr() == last_insn) {
        return e;
      }
    }
    return nullptr;
  }
}

int main() {
  bool ok = true;

  auto *src = new mcs::Source(Dyninst::Arch_x86_64, insns, funcs);
  auto *co = new pa::CodeObject(src);
  co->parse();
  pa::Function *f_calls = co->findFuncByEntry(src->region(), 0x000);
  pa::Function *f_tail = co->findFuncByEntry(src->region(), 0x080);
  if(!f_calls || !f_tail) {
    std::cerr << "f_calls or f_tail was not parsed\n";
    return EXIT_FAILURE;
  }
  ok = check("after parsing", f_calls, 1) && ok;
  ok = check("after parsing", f_tail, 2) && ok;

  // Take a call and a tail call out of the CFG, and destroy them as
  // CFGModifier::redirect does. Their source functions' callEdges() must drop them.
  pa::Edge *call = out_edge_from(f_calls, 0x000);
  pa::Edge *tail = out_edge_from(f_tail, 0x088);
  if(!call || !tail) {
    std::cerr << "the call at 0x0 or the tail call at 0x88 is not in callEdges()\n";
    return EXIT_FAILURE;
  }
  call->uninstall();
  pa::Edge::destroy(call, co);
  tail->uninstall();
  pa::Edge::destroy(tail, co);
  ok = check("after Edge::uninstall", f_calls, 0) && ok;
  ok = check("after Edge::uninstall", f_tail, 1) && ok;

  delete co;
  delete src;

  std::cerr << (ok ? "ok" : "FAILED") << "\n";
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
