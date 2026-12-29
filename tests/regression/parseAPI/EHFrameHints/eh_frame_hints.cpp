/*
 * A function that has no symbol and that nothing calls directly is found
 * from its FDE in .eh_frame.
 *
 * In the stripped library, the static function hidden is reached only through
 * the pointer stored in fde_hint_table. The test loads the library to take
 * hidden's address from that pointer, checks that an FDE starts there, and
 * parses the library with and without a filter that drops the hints taken
 * from .eh_frame: only without it does a function start at hidden.
 *
 * Usage: eh_frame_hints <library>
 */
#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"
#include "Symtab.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <link.h>
#include <vector>

namespace pa = Dyninst::ParseAPI;
namespace st = Dyninst::SymtabAPI;

namespace {

struct drop_eh_frame_starts : pa::SymtabCodeSource::hint_filt {
  bool operator()(st::Function *) override { return false; }
  bool filterEHFrameStart() override { return true; }
};

struct test_case {
  char const *name;
  pa::SymtabCodeSource::hint_filt *filter;
  bool expect_function;
};

// hidden's address in the file: the pointer the dynamic loader relocated,
// less the difference between the library's load and file addresses.
Dyninst::Address hidden_address(char const *library) {
  void *handle{dlopen(library, RTLD_NOW | RTLD_LOCAL)};
  if (handle == nullptr) {
    std::fprintf(stderr, "dlopen: %s\n", dlerror());
    return Dyninst::ADDRESS_INVALID;
  }
  using hidden_type = int (*)(int);
  auto const *table{static_cast<hidden_type const *>(dlsym(handle, "fde_hint_table"))};
  link_map *map{nullptr};
  Dyninst::Address address{Dyninst::ADDRESS_INVALID};
  if (table == nullptr || dlinfo(handle, RTLD_DI_LINKMAP, &map) != 0) {
    std::fprintf(stderr, "No fde_hint_table or link map: %s\n", dlerror());
  } else {
    address = reinterpret_cast<std::uintptr_t>(table[0]) - map->l_addr;
  }
  dlclose(handle);
  return address;
}

bool run(st::Symtab *symtab, Dyninst::Address hidden, test_case const &test) {
  pa::SymtabCodeSource source(symtab, test.filter);
  pa::CodeObject co(&source);
  pa::Function *found{nullptr};
  for (auto *f : co.funcs()) {
    if (f->addr() == hidden) {
      found = f;
    }
  }
  if (test.expect_function && (found == nullptr || found->blocks().empty())) {
    std::fprintf(stderr, "%s: no function with blocks at %lx\n", test.name, hidden);
    return false;
  }
  if (!test.expect_function && found != nullptr) {
    std::fprintf(stderr, "%s: unexpected function %s at %lx\n", test.name,
                 found->name().c_str(), hidden);
    return false;
  }
  return true;
}

}

int main(int argc, char **argv) {
  if (argc != 2) {
    std::fprintf(stderr, "Usage: %s <library>\n", argv[0]);
    return EXIT_FAILURE;
  }
  char const *library{argv[1]};

  Dyninst::Address const hidden{hidden_address(library)};
  if (hidden == Dyninst::ADDRESS_INVALID) {
    return EXIT_FAILURE;
  }

  st::Symtab *symtab{nullptr};
  if (!st::Symtab::openFile(symtab, library)) {
    std::fprintf(stderr, "Unable to open %s\n", library);
    return EXIT_FAILURE;
  }

  // Without these, the parse checks below would not show what they claim.
  if (!symtab->findSymbolByOffset(hidden).empty()) {
    std::fprintf(stderr, "A symbol names %lx: the library is not stripped\n", hidden);
    return EXIT_FAILURE;
  }
  bool has_fde{false};
  for (auto const &range : symtab->getEHFrameRanges()) {
    if (range.first == hidden) {
      has_fde = true;
    }
  }
  if (!has_fde) {
    std::fprintf(stderr, "No FDE starts at %lx\n", hidden);
    return EXIT_FAILURE;
  }

  drop_eh_frame_starts drop;
  std::vector<test_case> const tests{
      {"eh_frame hints", nullptr, true},
      {"eh_frame hints filtered out", &drop, false},
  };
  bool ok{true};
  for (auto const &test : tests) {
    if (!run(symtab, hidden, test)) {
      ok = false;
    }
  }
  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
