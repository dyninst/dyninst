// Checks the external linkage table ParseAPI builds -- what names a call that
// leaves the object -- against where the linker says such a call lands.
//
// See test_binaries/symtabAPI/plt_stubs, where each binary has a .linkage file
// listing, for every function it imports, the address objdump labels
// <name@plt>.  That is the stub a call reaches: the entry in .plt.sec where a
// two-level PLT puts one, and the .plt entry otherwise.  It is not always the
// entry the relocation belongs to, which is what the .expected files beside
// them hold.
//
//   plt_linkage <binary> <linkage file>

#include "CodeSource.h"
#include "plt_expectations.h"

#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace Dyninst;
using namespace Dyninst::ParseAPI;

int main(int argc, char **argv) {
  if (argc != 3) {
    std::cerr << "Usage: " << argv[0] << " <binary> <linkage file>\n";
    return EXIT_FAILURE;
  }

  std::vector<std::pair<Dyninst::Address, std::string>> entries;
  if (!read_plt_expectations(argv[2], entries)) {
    return EXIT_FAILURE;
  }
  std::map<Address, std::string> expected(entries.begin(), entries.end());

  SymtabCodeSource cs(argv[1]);
  auto const &linkage = cs.linkage();

  int failures = 0;
  for (auto const &want : expected) {
    auto found = linkage.find(want.first);
    if (found == linkage.end()) {
      // The address a call goes to, with nothing to say what it calls.
      std::cerr << "0x" << std::hex << want.first << std::dec << " ("
                << want.second << "): not in the linkage table\n";
      failures++;
    } else if (found->second != want.second) {
      std::cerr << "0x" << std::hex << want.first << std::dec << ": expected "
                << want.second << ", found " << found->second << '\n';
      failures++;
    }
  }

  if (failures) {
    std::cerr << argv[1] << ": " << failures << " of " << expected.size()
              << " stubs unnamed or misnamed\n";
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
