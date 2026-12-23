// Rewrite a program so that inserted code calls functions with arguments, run
// it, and let it check that every call received the arguments the snippet
// asked for. The program's main calls f1, f2 and f3 once each, in that order.
// After the rewrite they are (at one point, each new snippet is inserted before
// the earlier ones):
//
//   f1(x):
//     [inserted]       expect_four(1, ...); expect_four(2, ...);
//                      kept_minus_double = KEPT - record_and_double(x, KEPT);
//     [original code]  return x + 1;
//   f2(x, y):
//     [inserted]       expect_four(3, ...); expect_four(4, ...);
//                      reused_minus_triple = REUSED - record_and_triple(PLAIN, REUSED);
//     [original code]  return x * y;
//   f3(x, y, z):
//     [inserted]       expect_four(5, ...); expect_four(6, ...);
//     [original code]  return x - y + z;
//
// - expect_four(n, n + 0x100, n + 0x200, n + 0x300): two calls in a row at one
//   point. The second must get its own arguments, not the first's (#1708).
// - kept_minus_double: KEPT, the left operand, is in a register while
//   record_and_double runs, so the call must save and restore it; the call's
//   first argument must still read f1's x from the tramp frame, and
//   the return value must survive the restore. (A constant left operand of '+'
//   would be moved to the right and loaded after the call.)
// - reused_minus_triple: REUSED is one snippet object used twice. Its second
//   use gets back the register that kept its first value, which can be another
//   argument's register; both arguments must still arrive intact.
//
// The called functions record what they receive, and the mutatee's main checks
// it, how many calls ran, and both differences. The inserted code stores its
// results in globals, the only way the program can see them; each difference
// also checks the called function's return value.
//
// Usage: call_args <mutatee> <output directory>
// DYNINSTAPI_RT_LIB names the runtime library; the rewritten mutatee is run
// with the runtime library's directory in LD_LIBRARY_PATH.

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "BPatch.h"
#include "BPatch_binaryEdit.h"
#include "BPatch_function.h"
#include "BPatch_image.h"
#include "BPatch_point.h"
#include "BPatch_snippet.h"

namespace {

  // Must match KEPT, REUSED and PLAIN in mutatee.c.
  long const kKept = 0x0040000000000007L;
  long const kReused = 0x1234L;
  long const kPlain = 7L;

  std::string basename(std::string const &path) {
    auto const slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
  }

  // The mutatee's 'long' variable 'name'. Dyninst takes a variable's size from
  // its type. Without debug information it has no type for the variable and
  // would write four bytes, so give it one named 'long'. Which one the lookup
  // finds doesn't matter (GCC's debug information calls the type 'long int',
  // so it is usually Dyninst's built-in 'long'); only its size does.
  BPatch_variableExpr *find_long_variable(BPatch_image *image, char const *name) {
    BPatch_variableExpr *var = image->findVariable(name);
    if (!var) {
      return nullptr;
    }
    BPatch_type *const long_type = image->findType("long");
    if (!long_type) {
      std::cerr << "No type named long\n";
      return nullptr;
    }
    if (long_type->getSize() != sizeof(long)) {
      std::cerr << "The type long has " << long_type->getSize() << " bytes, expected "
                << sizeof(long) << '\n';
      return nullptr;
    }
    if (!var->setType(long_type)) {
      std::cerr << "Cannot set the type of " << name << '\n';
      return nullptr;
    }
    return var;
  }

  std::string dirname(std::string const &path) {
    auto const slash = path.rfind('/');
    return slash == std::string::npos ? "." : path.substr(0, slash);
  }

  BPatch_function *find_function(BPatch_image *image, char const *name) {
    std::vector<BPatch_function *> funcs;
    image->findFunction(name, funcs);
    if (funcs.size() != 1) {
      std::cerr << "Expected one function " << name << ", found " << funcs.size() << '\n';
      return nullptr;
    }
    return funcs[0];
  }

  // expect_four(call_number, call_number + 0x100, call_number + 0x200, call_number + 0x300)
  BPatch_snippet *make_expect_four(BPatch_function &expect_four, long call_number) {
    std::vector<BPatch_snippet *> args{
        new BPatch_constExpr(call_number), new BPatch_constExpr(call_number + 0x100),
        new BPatch_constExpr(call_number + 0x200), new BPatch_constExpr(call_number + 0x300)};
    return new BPatch_funcCallExpr(expect_four, args);
  }

  // Run 'exe' with 'libpath' prepended to LD_LIBRARY_PATH; true if it exits with 0.
  bool run(std::string const &exe, std::string const &libpath) {
    std::string ldpath = libpath;
    if (char const *old = std::getenv("LD_LIBRARY_PATH")) {
      if (*old) {
        ldpath += ":" + std::string(old);
      }
    }
    pid_t const pid = fork();
    if (pid < 0) {
      std::cerr << "fork: " << std::strerror(errno) << '\n';
      return false;
    }
    if (pid == 0) {
      setenv("LD_LIBRARY_PATH", ldpath.c_str(), 1);
      execl(exe.c_str(), exe.c_str(), static_cast<char *>(nullptr));
      _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid) {
      std::cerr << "waitpid: " << std::strerror(errno) << '\n';
      return false;
    }
    if (WIFSIGNALED(status)) {
      std::cerr << "rewritten mutatee killed by signal " << WTERMSIG(status) << '\n';
      return false;
    }
    if (WEXITSTATUS(status) != 0) {
      std::cerr << "rewritten mutatee exited with " << WEXITSTATUS(status) << '\n';
      return false;
    }
    return true;
  }

}

int main(int argc, char **argv) {
  if (argc != 3) {
    std::cerr << "Usage " << argv[0] << ": mutatee outdir\n";
    return EXIT_FAILURE;
  }
  std::string const mutatee = argv[1];
  std::string const outdir = argv[2];

  char const *rt = std::getenv("DYNINSTAPI_RT_LIB");
  if (!rt || !*rt) {
    std::cerr << "DYNINSTAPI_RT_LIB is not set\n";
    return EXIT_FAILURE;
  }

  BPatch bpatch;
  BPatch_binaryEdit *edit = bpatch.openBinary(mutatee.c_str(), false);
  if (!edit) {
    std::cerr << "Cannot open " << mutatee << '\n';
    return EXIT_FAILURE;
  }
  BPatch_image *image = edit->getImage();

  BPatch_function *expect_four = find_function(image, "expect_four");
  if (!expect_four) {
    return EXIT_FAILURE;
  }

  BPatch_function *record_and_double = find_function(image, "record_and_double");
  BPatch_function *f1 = find_function(image, "f1");
  BPatch_variableExpr *kept_minus_double = find_long_variable(image, "kept_minus_double");
  if (!record_and_double || !f1 || !kept_minus_double) {
    std::cerr << "Cannot find record_and_double, f1 or kept_minus_double\n";
    return EXIT_FAILURE;
  }
  std::vector<BPatch_point *> *f1_entry = f1->findPoint(BPatch_entry);
  if (!f1_entry || f1_entry->empty()) {
    std::cerr << "No entry point in f1\n";
    return EXIT_FAILURE;
  }
  std::vector<BPatch_snippet *> double_args{new BPatch_paramExpr(0), new BPatch_constExpr(kKept)};
  BPatch_funcCallExpr double_call(*record_and_double, double_args);
  BPatch_arithExpr kept_minus(BPatch_minus, BPatch_constExpr(kKept), double_call);
  if (!edit->insertSnippet(BPatch_arithExpr(BPatch_assign, *kept_minus_double, kept_minus),
                           *f1_entry)) {
    std::cerr << "Cannot insert the record_and_double call at f1's entry\n";
    return EXIT_FAILURE;
  }

  BPatch_function *record_and_triple = find_function(image, "record_and_triple");
  BPatch_function *f2 = find_function(image, "f2");
  BPatch_variableExpr *reused_minus_triple = find_long_variable(image, "reused_minus_triple");
  if (!record_and_triple || !f2 || !reused_minus_triple) {
    std::cerr << "Cannot find record_and_triple, f2 or reused_minus_triple\n";
    return EXIT_FAILURE;
  }
  std::vector<BPatch_point *> *f2_entry = f2->findPoint(BPatch_entry);
  if (!f2_entry || f2_entry->empty()) {
    std::cerr << "No entry point in f2\n";
    return EXIT_FAILURE;
  }
  // One snippet object for both uses of REUSED.
  BPatch_constExpr reused(kReused);
  BPatch_constExpr plain(kPlain);
  std::vector<BPatch_snippet *> triple_args{&plain, &reused};
  BPatch_arithExpr reused_minus(BPatch_minus, reused,
                                BPatch_funcCallExpr(*record_and_triple, triple_args));
  if (!edit->insertSnippet(BPatch_arithExpr(BPatch_assign, *reused_minus_triple, reused_minus),
                           *f2_entry)) {
    std::cerr << "Cannot insert the record_and_triple call at f2's entry\n";
    return EXIT_FAILURE;
  }

  long call_number = 1;
  for (char const *name : {"f1", "f2", "f3"}) {
    BPatch_function *func = find_function(image, name);
    if (!func) {
      return EXIT_FAILURE;
    }
    std::vector<BPatch_point *> *entries = func->findPoint(BPatch_entry);
    if (!entries || entries->empty()) {
      std::cerr << "No entry point in " << name << '\n';
      return EXIT_FAILURE;
    }
    std::vector<BPatch_snippet *> calls{make_expect_four(*expect_four, call_number),
                                        make_expect_four(*expect_four, call_number + 1)};
    call_number += 2;
    if (!edit->insertSnippet(BPatch_sequence(calls), *entries)) {
      std::cerr << "Cannot insert the calls at " << name << "'s entry\n";
      return EXIT_FAILURE;
    }
  }

  if (mkdir(outdir.c_str(), 0755) != 0 && errno != EEXIST) {
    std::cerr << "mkdir " << outdir << ": " << std::strerror(errno) << '\n';
    return EXIT_FAILURE;
  }
  std::string const rewritten = outdir + "/" + basename(mutatee);
  if (!edit->writeFile(rewritten.c_str())) {
    std::cerr << "Cannot write " << rewritten << '\n';
    return EXIT_FAILURE;
  }

  return run(rewritten, dirname(rt)) ? EXIT_SUCCESS : EXIT_FAILURE;
}
