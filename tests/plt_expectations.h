#ifndef DYNINST_TESTS_PLT_EXPECTATIONS_H
#define DYNINST_TESTS_PLT_EXPECTATIONS_H

#include "dyntypes.h"

#include <string>
#include <utility>
#include <vector>

// Reads one of the expectation files beside the binaries in
// test_binaries/symtabAPI/plt_stubs: a .expected or a .linkage file.  Each
// line is a hexadecimal address and a name; blank lines and lines starting
// with '#' are skipped.
//
// Returns false, after saying why on stderr, when the file can't be read, has
// a line that isn't an address and a name, or names nothing.
bool read_plt_expectations(const char *path,
                           std::vector<std::pair<Dyninst::Address, std::string>> &entries);

#endif
