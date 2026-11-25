// Checks the address SymtabAPI records for each PLT stub, against what the
// linker put there.
//
// See test_binaries/symtabAPI/plt_stubs, which holds the binaries and, beside
// each one, a .expected file naming the stub address of every function it
// imports.  Those addresses are read from the linker's own record -- objdump's
// <name@plt> labels, the relocation a lazy .plt entry pushes, or the .plt_call
// symbol on a ppc64le stub -- so this compares Dyninst against the linker
// rather than against itself.
//
// The binaries are never run, and none is for the architecture this is built
// for: SymtabAPI reads any of them, which is what lets one runner check all
// five.
//
//   plt_stubs <binary> <expected file>
//
// Every pair in the expected file must appear in the binding table.  Extra
// entries are reported and allowed: on ppc64le the table holds the data .plt
// as well as the stubs.

#include "Symtab.h"
#include "plt_expectations.h"

#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace st = Dyninst::SymtabAPI;

int main(int argc, char **argv)
{
  if (argc != 3)  {
    std::cerr << "Usage: " << argv[0] << " <binary> <expected file>\n";
    return EXIT_FAILURE;
  }

  std::vector<std::pair<Dyninst::Address, std::string>> entries;
  if (!read_plt_expectations(argv[2], entries))  {
    return EXIT_FAILURE;
  }
  std::map<std::string, Dyninst::Offset> expected;
  for (auto const &e : entries)  {
    if (!expected.emplace(e.second, e.first).second)  {
      std::cerr << argv[2] << ": " << e.second << " is listed twice\n";
      return EXIT_FAILURE;
    }
  }

  st::Symtab *symtab{};
  if (!st::Symtab::openFile(symtab, argv[1]))  {
    std::cerr << "Unable to open '" << argv[1] << "'\n";
    return EXIT_FAILURE;
  }

  std::vector<st::relocationEntry> fbt;
  symtab->getFuncBindingTable(fbt);

  // By name, since the table is in relocation order and may hold more than
  // the stubs.  A name can be there more than once: on ppc64le it is on both
  // the stub and its data .plt entry.  So a name passes if any of its
  // addresses is the expected one.
  std::map<std::string, std::vector<Dyninst::Offset>> got;
  for (auto const &r : fbt)  {
    got[r.name()].push_back(r.target_addr());
  }

  int failures{0};
  for (auto const &want : expected)  {
    auto found = got.find(want.first);
    if (found == got.end())  {
      std::cerr << want.first << ": no entry in the function binding table\n";
      failures++;
      continue;
    }
    bool ok{false};
    for (auto addr : found->second)  {
      if (addr == want.second)  {
        ok = true;
      }
    }
    if (!ok)  {
      std::cerr << want.first << ": expected stub at 0x" << std::hex
                << want.second << ", found";
      for (auto addr : found->second)  {
        std::cerr << " 0x" << addr;
      }
      std::cerr << std::dec << '\n';
      failures++;
    }
  }

  // A check on the .expected file, not on Dyninst: two functions can't share
  // a stub, so two names at one address mean the file is wrong.
  std::map<Dyninst::Offset, std::string> byAddr;
  for (auto const &want : expected)  {
    auto prev = byAddr.find(want.second);
    if (prev != byAddr.end())  {
      std::cerr << "0x" << std::hex << want.second << std::dec
                << ": expected for both " << prev->second << " and "
                << want.first << '\n';
      failures++;
    }
    byAddr[want.second] = want.first;
  }

  if (fbt.size() > expected.size())  {
    std::cout << argv[1] << ": " << fbt.size() << " entries for "
              << expected.size() << " stubs; the rest are not checked\n";
  }
  if (failures)  {
    std::cerr << argv[1] << ": " << failures << " of " << expected.size()
              << " stubs wrong\n";
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
