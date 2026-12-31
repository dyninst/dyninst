/*
 * Symbol::getElfOther returns the st_other byte of the ELF symbol a Symbol was
 * read from, and -1 for a Symbol that was not read from ELF.
 *
 * This program is its own input.  dyninst_hidden_function has hidden
 * visibility, which st_other holds in its low two bits on every architecture.
 * On ppc64 (ELFv2), st_other also holds the local entry field (bits 5-7).  For
 * both functions here, the field must agree with the function's first two
 * instructions, read through Symtab: 3 (the local entry is 8 bytes in) when
 * they set r2 to the TOC, else 0 or 1 (a single entry point).
 * dyninst_toc_function reads a global variable, which normally goes through
 * the TOC; code built for PC-relative addressing needs no TOC.
 *
 * Writing the program with Symtab must keep the whole byte.  With the argument
 * 'write', the program sets bits above the visibility, writes itself, and
 * checks the copy, so this is checked on every architecture.  Writing needs
 * code generation for the host, so that runs as a test of its own.
 */
#include "Symbol.h"
#include "Symtab.h"

#include <elf.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

extern "C" {
__attribute__((visibility("hidden"), noinline)) int
dyninst_hidden_function(int x)
{
  return x + 1;
}

int dyninst_toc_variable = 5;

__attribute__((noinline)) int dyninst_toc_function()
{
  return dyninst_toc_variable;
}
}

namespace st = Dyninst::SymtabAPI;

namespace {

// The symbol of 'name' in the static symbol table, or nullptr.
st::Symbol *findStatic(st::Symtab *self, std::string const &name)
{
  std::vector<st::Symbol *> found;
  self->findSymbol(found, name, st::Symbol::ST_UNKNOWN, st::mangledName);
  for (auto *s : found)  {
    if (s->isInSymtab())  {
      return s;
    }
  }
  return nullptr;
}

// Whether the first two instructions of 'sym' set r2 to the TOC:
// "addis r2,r12,hi" or "lis r2,hi", then "addi r2,r2,lo".  False, with
// 'readable' false, if Symtab has no code for it.
bool setsTOC(st::Symbol const *sym, bool &readable)
{
  st::Region *reg{sym->getRegion()};
  readable = false;
  if (!reg || !reg->getPtrToRawData())  {
    return false;
  }
  Dyninst::Offset const off{sym->getOffset() - reg->getMemOffset()};
  if (off + 8 > reg->getDiskSize())  {
    return false;
  }
  readable = true;
  std::uint32_t insn[2];
  std::memcpy(insn, static_cast<char const *>(reg->getPtrToRawData()) + off,
              sizeof insn);
  bool const high{(insn[0] & 0xffff0000) == 0x3c4c0000 ||
                  (insn[0] & 0xffff0000) == 0x3c400000};
  bool const low{(insn[1] & 0xffff0000) == 0x38420000};
  return high && low;
}

// On ppc64, check that the local entry field of 'name' agrees with its code.
int checkLocalEntry(st::Symtab *self, std::string const &name)
{
  st::Symbol *sym{findStatic(self, name)};
  if (!sym)  {
    std::fprintf(stderr, "%s not found\n", name.c_str());
    return 1;
  }
  bool readable{};
  bool const toc{setsTOC(sym, readable)};
  if (!readable)  {
    std::fprintf(stderr, "%s: no code to read\n", name.c_str());
    return 1;
  }
  int const other{sym->getElfOther()};
  int const field{(other >> 5) & 7};
  bool const ok{other >= 0 && (toc ? field == 3 : field <= 1)};
  if (!ok)  {
    std::fprintf(stderr,
                 "%s: st_other %d, local entry field %d, but its code %s "
                 "set r2 (expected %s)\n",
                 name.c_str(), other, field, toc ? "does" : "does not",
                 toc ? "3" : "0 or 1");
    return 1;
  }
  std::printf("%s: local entry field %d, code %s set r2\n", name.c_str(),
              field, toc ? "does" : "does not");
  return 0;
}

// Write 'self' to 'path' with the local entry field of dyninst_hidden_function
// set to 3, read it back, and check that st_other is what was set.
int checkWritten(st::Symtab *self, std::string const &path)
{
  char const *const name{"dyninst_hidden_function"};
  int const expected{(3 << 5) | STV_HIDDEN};
  st::Symbol *sym{findStatic(self, name)};
  if (!sym)  {
    std::fprintf(stderr, "%s not found\n", name);
    return 1;
  }
  sym->setElfOther(expected);
  if (!self->emit(path))  {
    std::fprintf(stderr, "cannot write %s\n", path.c_str());
    return 1;
  }
  st::Symtab *written{nullptr};
  if (!st::Symtab::openFile(written, path))  {
    std::fprintf(stderr, "cannot open %s\n", path.c_str());
    return 1;
  }
  st::Symbol *copy{findStatic(written, name)};
  int const other{copy ? copy->getElfOther() : -1};
  if (other != expected)  {
    std::fprintf(stderr, "%s in the written file: st_other %d, expected %d\n",
                 name, other, expected);
    return 1;
  }
  return 0;
}

}

int main(int argc, char **argv)
{
  st::Symtab *self{nullptr};
  if (!st::Symtab::openFile(self, argv[0]))  {
    std::fprintf(stderr, "cannot open %s\n", argv[0]);
    return EXIT_FAILURE;
  }
  if (argc > 1)  {
    if (std::string{argv[1]} != "write")  {
      std::fprintf(stderr, "usage: %s [write]\n", argv[0]);
      return EXIT_FAILURE;
    }
    int const failures{checkWritten(self, std::string{argv[0]} + ".written")};
    std::printf("%s\n", failures ? "FAILED" : "PASSED");
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
  }
  int failures{0};

  st::Symbol *hidden{findStatic(self, "dyninst_hidden_function")};
  if (!hidden)  {
    std::fprintf(stderr, "dyninst_hidden_function not found\n");
    return EXIT_FAILURE;
  }
  int const other{hidden->getElfOther()};
  if (other < 0 || ELF64_ST_VISIBILITY(other) != STV_HIDDEN)  {
    std::fprintf(stderr,
                 "dyninst_hidden_function: st_other %d, expected visibility "
                 "STV_HIDDEN (%d)\n",
                 other, STV_HIDDEN);
    ++failures;
  }

  if (self->getArchitecture() == Dyninst::Arch_ppc64)  {
    failures += checkLocalEntry(self, "dyninst_hidden_function");
    failures += checkLocalEntry(self, "dyninst_toc_function");
  }

  st::Symbol made{};
  if (made.getElfOther() != -1)  {
    std::fprintf(stderr, "a Symbol made in memory: st_other %d, expected -1\n",
                 made.getElfOther());
    ++failures;
  }

  std::printf("%s\n", failures ? "FAILED" : "PASSED");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
