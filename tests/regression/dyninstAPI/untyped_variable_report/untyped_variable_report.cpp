// Check what Dyninst reports when a snippet uses a variable it cannot access
// as the tool may expect. The program has no debug information
// (untypedVariableSize in test_binaries), so no variable has a type.
//
// A variable without a type and without a size in its symbol is read and
// written with the size of an int, so Dyninst reports, once for each
// variable, that the tool should set its type:
//
// - taking the variable's address is not reported;
// - a snippet that assigns to it is reported, the second one is not;
// - after BPatch_variableExpr::setType nothing is reported, and the variable
//   has the size of the type.
//
// A snippet cannot load or store a whole array: that is reported when its
// code is generated, and writing the rewritten program then fails.
//
// Usage: untyped_variable_report <program> <rewritten program>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "BPatch.h"
#include "BPatch_binaryEdit.h"
#include "BPatch_function.h"
#include "BPatch_image.h"
#include "BPatch_point.h"
#include "BPatch_snippet.h"

namespace {

  std::vector<std::string> reports;

  void record_report(BPatchErrorLevel, int, const char *const *params) {
    reports.push_back(params[0]);
  }

  // True if exactly 'expected' reports arrived since the last call, and each
  // names 'variable' and setType.
  bool check_reports(char const *what, std::size_t expected, char const *variable) {
    bool ok = reports.size() == expected;
    for (auto const &r : reports) {
      if (r.find(variable) == std::string::npos || r.find("setType") == std::string::npos) {
        ok = false;
      }
    }
    if (!ok) {
      std::cerr << what << ": expected " << expected << " report(s) naming " << variable
                << " and setType, got " << reports.size() << '\n';
      for (auto const &r : reports) {
        std::cerr << "  " << r << '\n';
      }
    }
    reports.clear();
    return ok;
  }

  // A dereference of a void pointer is a load without a size (0). The code
  // generator loads an address-sized value and must not refuse it.
  bool check_void_dereference(BPatch &bpatch, char const *program, std::string const &rewritten) {
    BPatch_binaryEdit *edit = bpatch.openBinary(program, false);
    if (!edit) {
      std::cerr << "Cannot open " << program << '\n';
      return false;
    }
    BPatch_image *image = edit->getImage();
    BPatch_variableExpr *pointer = image->findVariable("var8");
    BPatch_variableExpr *target = image->findVariable("alias8a");
    BPatch_type *void_pointer = image->findType("void *");
    BPatch_type *long_type = bpatch.createScalar("long", sizeof(long));
    if (!pointer || !target || !void_pointer || !long_type || !pointer->setType(void_pointer) ||
        !target->setType(long_type)) {
      std::cerr << "Cannot set up the dereference of a void pointer\n";
      return false;
    }
    BPatch_arithExpr dereference(BPatch_deref, *pointer);
    if (!dereference.getType() || dereference.getType()->getSize() != 0) {
      std::cerr << "the dereference of a void pointer does not have size 0\n";
      return false;
    }
    BPatch_arithExpr load(BPatch_assign, *target, dereference);

    std::vector<BPatch_function *> functions;
    image->findFunction("main", functions);
    std::vector<BPatch_point *> *entry =
        functions.size() == 1 ? functions[0]->findPoint(BPatch_entry) : nullptr;
    if (!entry || entry->size() != 1) {
      std::cerr << "Cannot find the entry of main\n";
      return false;
    }
    reports.clear();
    edit->insertSnippet(load, *entry);
    bool const written = edit->writeFile(rewritten.c_str());
    if (!written || !reports.empty()) {
      std::cerr << "dereference of a void pointer: writeFile returned " << written << " with "
                << reports.size() << " report(s), expected success and none\n";
      for (auto const &r : reports) {
        std::cerr << "  " << r << '\n';
      }
      reports.clear();
      return false;
    }
    return true;
  }

}

int main(int argc, char **argv) {
  if (argc != 3) {
    std::cerr << "Usage " << argv[0] << ": program rewritten-program\n";
    return EXIT_FAILURE;
  }

  BPatch bpatch;
  BPatch_binaryEdit *edit = bpatch.openBinary(argv[1], false);
  if (!edit) {
    std::cerr << "Cannot open " << argv[1] << '\n';
    return EXIT_FAILURE;
  }
  BPatch_image *image = edit->getImage();

  // nosize and marker1 have symbols that record no size.
  BPatch_variableExpr *reported = image->findVariable("nosize");
  BPatch_variableExpr *typed_by_tool = image->findVariable("marker1");
  BPatch_variableExpr *array = image->findVariable("array16");
  if (!reported || !typed_by_tool || !array) {
    std::cerr << "Cannot find nosize, marker1 or array16\n";
    return EXIT_FAILURE;
  }

  // Looking the variables up reports nothing.
  bpatch.registerErrorCallback(record_report);
  bool ok = check_reports("after findVariable", 0, "");

  BPatch_constExpr one(1L);

  BPatch_arithExpr address(BPatch_addr, *reported);
  ok &= check_reports("address of nosize", 0, "nosize");

  BPatch_arithExpr first(BPatch_assign, *reported, one);
  ok &= check_reports("first assignment to nosize", 1, "nosize");
  BPatch_arithExpr second(BPatch_assign, *reported, BPatch_arithExpr(BPatch_plus, *reported, one));
  ok &= check_reports("second assignment to nosize", 0, "nosize");

  BPatch_type *long_type = bpatch.createScalar("long", sizeof(long));
  if (!long_type || !typed_by_tool->setType(long_type)) {
    std::cerr << "Cannot set the type of marker1\n";
    return EXIT_FAILURE;
  }
  if (typed_by_tool->getSize() != sizeof(long)) {
    std::cerr << "marker1 has size " << typed_by_tool->getSize() << ", expected " << sizeof(long)
              << '\n';
    ok = false;
  }
  BPatch_arithExpr typed(BPatch_assign, *typed_by_tool, one);
  ok &= check_reports("assignment to marker1", 0, "marker1");

  // A snippet cannot store a whole array: generating its code is reported and
  // fails, and so does writing the rewritten program.
  unsigned const array_size = 16;
  BPatch_type *array_type = bpatch.createScalar("sixteen_bytes", array_size);
  if (!array_type || !array->setType(array_type)) {
    std::cerr << "Cannot set the type of array16\n";
    return EXIT_FAILURE;
  }
  BPatch_arithExpr whole_array(BPatch_assign, *array, one);
  ok &= check_reports("assignment to the whole array16", 0, "array16");

  std::vector<BPatch_function *> functions;
  image->findFunction("main", functions);
  std::vector<BPatch_point *> *entry =
      functions.size() == 1 ? functions[0]->findPoint(BPatch_entry) : nullptr;
  if (!entry || entry->size() != 1) {
    std::cerr << "Cannot find the entry of main\n";
    return EXIT_FAILURE;
  }
  edit->insertSnippet(whole_array, *entry);
  bool const written = edit->writeFile(argv[2]);
  std::string const size_text = std::to_string(array_size) + " bytes";
  bool size_reported = false;
  for (auto const &r : reports) {
    size_reported |= r.find("store") != std::string::npos && r.find(size_text) != std::string::npos;
  }
  if (written || !size_reported) {
    std::cerr << "storing the whole array16: writeFile returned " << written
              << ", expected a report of a store of " << size_text << '\n';
    for (auto const &r : reports) {
      std::cerr << "  " << r << '\n';
    }
    ok = false;
  }

  reports.clear();
  ok &= check_void_dereference(bpatch, argv[1], std::string(argv[2]) + "_void_dereference");

  return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
