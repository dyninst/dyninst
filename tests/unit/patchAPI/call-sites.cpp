#include "CFG.h"
#include "CodeObject.h"
#include "PatchCFG.h"
#include "PatchObject.h"

#include "../parseAPI/memory_code_source.h"

#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

/*
 * What PatchBlock reports for a block that ends in each kind of call site.
 *
 * - containsCall(): the call sites are ParseAPI's Function::callEdges(), which
 *   PatchFunction::callBlocks() is built from, so a block contains a call
 *   exactly when it is a call block: a call, a system call or a tail call.
 * - containsDynamicCall(): a function called through a pointer, by a call or a
 *   tail call. A system call has no callee function.
 * - getCallee(): the function a call or a direct tail call goes to.
 *
 * The code is hand-encoded, so each architecture is tested on any host.
 */

namespace {
  namespace pa = Dyninst::ParseAPI;
  namespace pp = Dyninst::PatchAPI;
  namespace mcs = memory_code_source;
  using Dyninst::Address;

  constexpr Address none = ~Address{0};

  struct Case {
    Address insn;  // the block's last instruction
    bool call_site;
    bool dynamic;
    Address callee;
  };

  struct Arch {
    std::string name;
    Dyninst::Architecture arch;
    std::vector<mcs::Insn> insns;
    std::vector<mcs::Func> funcs;
    std::vector<Case> cases;
  };

  pp::PatchBlock *block_ending_at(pa::CodeObject &co, pp::PatchObject &obj, Address insn) {
    for(auto *f : co.funcs()) {
      for(auto *b : f->blocks()) {
        if(b->last() == insn) {
          return obj.getBlock(b);
        }
      }
    }
    return nullptr;
  }

  bool check_cases(Arch const &a, pa::CodeObject &co, pp::PatchObject &obj) {
    bool ok = true;
    for(auto const &c : a.cases) {
      std::ostringstream where;
      where << a.name << " 0x" << std::hex << c.insn << ": ";
      pp::PatchBlock *b = block_ending_at(co, obj, c.insn);
      if(!b) {
        std::cerr << where.str() << "no block ends here\n";
        ok = false;
        continue;
      }
      if(b->containsCall() != c.call_site) {
        std::cerr << where.str() << "containsCall() is " << b->containsCall() << "\n";
        ok = false;
      }
      if(b->containsDynamicCall() != c.dynamic) {
        std::cerr << where.str() << "containsDynamicCall() is " << !c.dynamic << "\n";
        ok = false;
      }
      pp::PatchFunction *callee = b->getCallee();
      Address const got = callee ? callee->addr() : none;
      if(got != c.callee) {
        std::cerr << where.str() << "getCallee() is " << (callee ? callee->name() : "none") << "\n";
        ok = false;
      }
    }
    return ok;
  }

  // A block contains a call exactly when it is one of its function's call
  // blocks, and PatchEdge::interproc() is the ParseAPI edge's.
  bool check_consistency(Arch const &a, pa::CodeObject &co, pp::PatchObject &obj) {
    bool ok = true;
    for(auto *f : co.funcs()) {
      pp::PatchFunction *pf = obj.getFunc(f);
      auto const &calls = pf->callBlocks();
      for(auto *pb : pf->blocks()) {
        bool const in_calls = calls.count(pb) != 0;
        if(pb->containsCall() != in_calls) {
          std::cerr << a.name << " " << pf->name() << " block 0x" << std::hex << pb->start() << std::dec
                    << (in_calls ? " is" : " is not") << " a call block, but containsCall() is "
                    << pb->containsCall() << "\n";
          ok = false;
        }
        for(auto *pe : pb->targets()) {
          if(pe->interproc() != pe->edge()->interproc()) {
            std::cerr << a.name << " block 0x" << std::hex << pb->start() << std::dec
                      << ": PatchEdge::interproc() differs from the ParseAPI edge's\n";
            ok = false;
          }
        }
      }
    }
    return ok;
  }

  // clang-format off
  Arch x86_64() {
    return {"x86_64", Dyninst::Arch_x86_64,
      {
        // f_calls
        {0x000, {0xe8, 0x3b, 0x01, 0x00, 0x00}},        // call f_leaf
        {0x005, {0xff, 0xd0}},                          // call *%rax
        {0x007, {0x0f, 0x05}},                          // syscall
        {0x009, {0xc3}},                                // ret
        // f_branches
        {0x040, {0x85, 0xff}},                          // test %edi, %edi
        {0x042, {0x74, 0x05}},                          // je 0x49
        {0x044, {0xb8, 0x01, 0x00, 0x00, 0x00}},        // mov $1, %eax
        {0x049, {0xeb, 0x01}},                          // jmp 0x4c
        {0x04b, {0x90}},                                // nop
        {0x04c, {0xc3}},                                // ret
        // f_tail
        {0x080, {0x85, 0xff}},                          // test %edi, %edi
        {0x082, {0x0f, 0x84, 0xb8, 0x00, 0x00, 0x00}},  // je f_leaf     (conditional tail call)
        {0x088, {0xe9, 0xb3, 0x00, 0x00, 0x00}},        // jmp f_leaf    (tail call)
        // f_indtail
        {0x0c0, {0x55}},                                // push %rbp
        {0x0c1, {0x48, 0x89, 0xe5}},                    // mov %rsp, %rbp
        {0x0c4, {0xc9}},                                // leave
        {0x0c5, {0xff, 0xe0}},                          // jmp *%rax     (indirect tail call)
        // f_indjmp
        {0x100, {0x48, 0x89, 0xf8}},                    // mov %rdi, %rax
        {0x103, {0x48, 0x83, 0xc0, 0x08}},              // add $8, %rax
        {0x107, {0xff, 0xe0}},                          // jmp *%rax     (indirect jump)
        // f_leaf
        {0x140, {0x31, 0xc0}},                          // xor %eax, %eax
        {0x142, {0xc3}},                                // ret
      },
      {{0x000, "f_calls"}, {0x040, "f_branches"}, {0x080, "f_tail"}, {0x0c0, "f_indtail"},
       {0x100, "f_indjmp"}, {0x140, "f_leaf"}},
      {
        // insn   call site  dynamic  callee
        {0x000,   true,      false,   0x140},
        {0x005,   true,      true,    none},
        {0x007,   true,      false,   none},
        {0x009,   false,     false,   none},
        {0x042,   false,     false,   none},
        {0x049,   false,     false,   none},
        {0x082,   true,      false,   0x140},
        {0x088,   true,      false,   0x140},
        {0x0c5,   true,      true,    none},
        {0x107,   false,     false,   none},
        {0x142,   false,     false,   none},
      }};
  }

  Arch aarch64() {
    return {"aarch64", Dyninst::Arch_aarch64,
      {
        // f_calls
        {0x000, {0x40, 0x00, 0x00, 0x94}},  // bl f_leaf
        {0x004, {0x20, 0x00, 0x3f, 0xd6}},  // blr x1
        {0x008, {0xc0, 0x03, 0x5f, 0xd6}},  // ret
        // f_branches
        {0x040, {0x1f, 0x00, 0x00, 0xf1}},  // cmp x0, #0
        {0x044, {0x40, 0x00, 0x00, 0x54}},  // b.eq 0x4c
        {0x048, {0x21, 0x00, 0x80, 0xd2}},  // mov x1, #1
        {0x04c, {0xc0, 0x03, 0x5f, 0xd6}},  // ret
        // f_tail
        {0x080, {0x1f, 0x00, 0x00, 0xf1}},  // cmp x0, #0
        {0x084, {0xe0, 0x03, 0x00, 0x54}},  // b.eq f_leaf  (conditional tail call)
        {0x088, {0x1e, 0x00, 0x00, 0x14}},  // b f_leaf     (tail call)
        // f_indtail
        {0x0c0, {0x01, 0x20, 0x00, 0x91}},  // add x1, x0, #8
        {0x0c4, {0x20, 0x00, 0x1f, 0xd6}},  // br x1        (indirect tail call, by the heuristics)
        // f_leaf
        {0x100, {0x00, 0x00, 0x80, 0xd2}},  // mov x0, #0
        {0x104, {0xc0, 0x03, 0x5f, 0xd6}},  // ret
      },
      {{0x000, "f_calls"}, {0x040, "f_branches"}, {0x080, "f_tail"}, {0x0c0, "f_indtail"},
       {0x100, "f_leaf"}},
      {
        // insn   call site  dynamic  callee
        {0x000,   true,      false,   0x100},
        {0x004,   true,      true,    none},
        {0x008,   false,     false,   none},
        {0x044,   false,     false,   none},
        {0x084,   true,      false,   0x100},
        {0x088,   true,      false,   0x100},
        {0x0c4,   true,      true,    none},
        {0x104,   false,     false,   none},
      }};
  }
  // clang-format on

  bool run(Arch const &a) {
    auto *src = new mcs::Source(a.arch, a.insns, a.funcs);
    auto *co = new pa::CodeObject(src);
    co->parse();
    auto *obj = pp::PatchObject::create(co, 0);
    bool ok = check_cases(a, *co, *obj);
    ok = check_consistency(a, *co, *obj) && ok;
    delete obj;
    delete co;
    delete src;
    std::cerr << a.name << ": " << (ok ? "ok" : "FAILED") << "\n";
    return ok;
  }
}

int main() {
  bool ok = true;
  ok = run(x86_64()) && ok;
  ok = run(aarch64()) && ok;
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
