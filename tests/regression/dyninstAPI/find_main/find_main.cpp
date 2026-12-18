#include "BPatch.h"
#include "dyninstAPI/src/binaryEdit.h"
#include "dyninstAPI/src/debug.h"
#include "dyninstAPI/src/find_main.h"
#include "dyninstAPI/src/image.h"
#include "dyninstAPI/src/mapped_object.h"
#include "Symtab.h"

#include <array>
#include <iostream>
#include <string>
#include <vector>

namespace st = Dyninst::SymtabAPI;

static bool test_symbols(st::Symtab *, bool expect_main);
static std::vector<st::Symbol *> dedupe_syms_by_loc(std::vector<st::Symbol *>);

struct sym_t {
  char const *section_name;
  char const *symbol_name;
  st::Symbol::SymbolType type;
  Dyninst::Address expected;
};

std::ostream &operator<<(std::ostream &os, sym_t const &sym) {
  return os << sym.section_name << "@" << std::hex << sym.expected << ": " << sym.symbol_name;
}

// clang-format off
static std::array<sym_t, 5> symbols = {{
  {".text", "main", st::Symbol::SymbolType::ST_FUNCTION, Dyninst::ADDRESS_INVALID},
  {".text", "_start", st::Symbol::SymbolType::ST_FUNCTION, Dyninst::ADDRESS_INVALID},
  {".init", "_init", st::Symbol::SymbolType::ST_FUNCTION, Dyninst::ADDRESS_INVALID},
  {".fini", "_fini", st::Symbol::SymbolType::ST_FUNCTION, Dyninst::ADDRESS_INVALID},
  {".dynamic", "_DYNAMIC", st::Symbol::SymbolType::ST_OBJECT, Dyninst::ADDRESS_INVALID}}
};

// clang-format on

int main(int argc, char **argv) {
  // With no-main, find_main must not name a main in the stripped file.
  bool const no_main{argc == 4 && std::string{argv[3]} == "no-main"};
  if(argc != 3 && !no_main) {
    std::cerr << "Usage: " << argv[0] << " file_with_syms file_without_syms [no-main]\n";
    return EXIT_FAILURE;
  }

  // Find all of the actual address from the unstripped binary
  {
    st::Symtab *symtab{};
    if(!st::Symtab::openFile(symtab, argv[1])) {
      std::cerr << "Unable to open " << argv[1] << "\n";
      return EXIT_FAILURE;
    }

    for(auto &sym : symbols) {
      st::Region *reg{};
      if(symtab->findRegion(reg, sym.section_name)) {
        std::vector<st::Symbol *> syms{};
        if(symtab->findSymbol(syms, sym.symbol_name)) {
          sym.expected = syms[0]->getOffset();
        } else {
          // If the section exists but there is no symbol, then
          // the symbol inserted by 'add_missing_symbols' will point
          // to the section.
          sym.expected = reg->getMemOffset();
        }
      }
    }

    st::Symtab::closeSymtab(symtab);
  }

  for(auto name : {argv[1], argv[2]}) {
    std::cout << "Checking " << name << "\n";
    bool const expect_main{!(no_main && name == argv[2])};

    BPatch bpatch;
    auto *edit = bpatch.openBinary(name);
    if(!edit) {
      std::cerr << "Failed to openBinary " << name << "\n";
      return EXIT_FAILURE;
    }

    auto *symtab = edit->lowlevel_edit()->getMappedObject()->parse_img()->getObject();

    // Ensure required symbols exist, are unique, and match the value
    // from the symbol in the non-stripped binary
    if(!test_symbols(symtab, expect_main)) {
      return EXIT_FAILURE;
    }
  }

  return EXIT_SUCCESS;
}

bool test_symbols(st::Symtab *symtab, bool expect_main) {
  for(auto const &sym : symbols) {
    if(!expect_main && std::string{sym.symbol_name} == "main") {
      std::vector<st::Symbol *> syms{};
      if(symtab->findSymbol(syms, sym.symbol_name)) {
        std::cerr << "Found 'main' at " << std::hex << syms[0]->getOffset()
                  << ", but there should be none\n";
        return false;
      }
      std::cout << "test_symbols found no main, as expected\n";
      continue;
    }
    st::Region *reg{};
    if(symtab->findRegion(reg, sym.section_name)) {
      std::vector<st::Symbol *> syms{};
      if(!symtab->findSymbol(syms, sym.symbol_name)) {
        std::cerr << "Didn't find '" << sym.symbol_name << "'\n";
        return false;
      }
      syms = dedupe_syms_by_loc(std::move(syms));
      if(syms.size() != 1U) {
        std::cerr << "Found too many symbols for '" << sym.symbol_name << "'\n";
        std::cerr << "Found more than one '" << sym.symbol_name << "' in Symtab: ";
        for(auto *s : syms) {
          std::cerr << s->getMangledName() << "@" << s->getOffset() << ", ";
        }
        std::cerr << "\n";
        return false;
      }
      if(syms[0]->getType() != sym.type) {
        std::cerr << "Incorrect type for '" << sym.symbol_name << "'\n"
                  << "expected '" << st::Symbol::symbolType2Str(sym.type) << "', "
                  << "got '" << st::Symbol::symbolType2Str(syms[0]->getType()) << "'\n";
        return false;
      }

      auto const addr = syms[0]->getOffset();
      if(addr != sym.expected) {
        std::cerr << "Addresses don't match\n  " << sym << "\nimage=" << std::hex << addr << "\n";
        return false;
      }
      std::cout << "test_symbols found " << sym.symbol_name << "@" << std::hex
                << syms[0]->getOffset() << " in " << sym.section_name << "\n";
    } else {
      if(sym.expected != Dyninst::ADDRESS_INVALID) {
        std::cerr << "Didn't find region " << sym.section_name << " for known symbol "
                  << sym.symbol_name << "\n";
        return false;
      }
    }
  }
  return true;
}

std::vector<st::Symbol *> dedupe_syms_by_loc(std::vector<st::Symbol *> syms) {
  // On some platforms (e.g., RISCV64), a symbol can be both in .symtab
  // and .dynstr. We only need one of them.

  // If there are more than two duplicates, something else happened
  if(syms.size() != 2U) {
    return syms;
  }

  auto *s1 = syms[0];
  auto *s2 = syms[1];

  // Actual duplicates
  if(*s1 == *s2) {
    return syms;
  }

  // Different modules
  if(!(*s1->getModule() == *s2->getModule())) {
    return syms;
  }

  // Different symbol types (e.g, FUNC vs OBJECT)
  if(s1->getType() != s2->getType()) {
    return syms;
  }

  // Point to different locations
  if(s1->getOffset() != s2->getOffset()) {
    return syms;
  }

  const bool in_symtab = (s1->isInSymtab() && s2->isInSymtab());
  const bool in_dynstr = (s1->isInDynSymtab() && s2->isInDynSymtab());

  // In the same section
  if(in_symtab || in_dynstr) {
    return syms;
  }

  // They are equal, but in different regions.
  // It doesn't matter which one we choose
  return {syms[0]};
}
