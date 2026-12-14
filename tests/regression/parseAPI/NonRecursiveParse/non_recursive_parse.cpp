/*
 * A non-recursive parse does not follow call edges, so a callee may have no
 * Function. Parse one function of this executable non-recursively, with hints
 * for no other function, and check that only that function is parsed and that
 * its call has a fallthrough edge.
 */
#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"
#include "Function.h"
#include "Symtab.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace pa = Dyninst::ParseAPI;
namespace st = Dyninst::SymtabAPI;

volatile int sink;

extern "C" __attribute__((noinline)) int nonrec_callee(int x) {
  sink = x;
  return sink * 3;
}

extern "C" __attribute__((noinline)) int nonrec_caller(int x) {
  return nonrec_callee(x) + 1;
}

namespace {

// Drop every hint except the caller's, so the callee has no Function.
struct keep_only : pa::SymtabCodeSource::hint_filt {
  Dyninst::Address keep;
  explicit keep_only(Dyninst::Address a) : keep(a) {}
  bool operator()(st::Function *f) override { return f->getOffset() != keep; }
};

}

int main() {
  st::Symtab *symtab = nullptr;
  if (!st::Symtab::openFile(symtab, "/proc/self/exe")) {
    std::fprintf(stderr, "Unable to open /proc/self/exe\n");
    return EXIT_FAILURE;
  }

  std::vector<st::Symbol *> syms;
  if (!symtab->findSymbol(syms, "nonrec_caller", st::Symbol::ST_FUNCTION) || syms.empty()) {
    std::fprintf(stderr, "No symbol nonrec_caller\n");
    return EXIT_FAILURE;
  }
  Dyninst::Address const entry = syms[0]->getOffset();

  keep_only filt(entry);
  pa::SymtabCodeSource source(symtab, &filt);
  constexpr bool ignore_parse = true;
  pa::CodeObject co(&source, nullptr, nullptr, false, ignore_parse);
  constexpr bool recursive = false;
  co.parse(entry, recursive);

  pa::Function *caller = nullptr;
  int parsed = 0;
  for (auto *f : co.funcs()) {
    if (!f->parsed()) {
      continue;
    }
    ++parsed;
    if (f->addr() == entry) {
      caller = f;
    }
  }
  if (!caller) {
    std::fprintf(stderr, "nonrec_caller was not parsed\n");
    return EXIT_FAILURE;
  }
  if (parsed != 1) {
    std::fprintf(stderr, "Expected 1 parsed function, found %d\n", parsed);
    return EXIT_FAILURE;
  }

  int call_ft = 0;
  for (auto *b : caller->blocks()) {
    for (auto *e : b->targets()) {
      if (e->type() == pa::CALL_FT) {
        ++call_ft;
      }
    }
  }
  if (call_ft != 1) {
    std::fprintf(stderr, "Expected 1 call fallthrough edge in nonrec_caller, found %d\n", call_ft);
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
