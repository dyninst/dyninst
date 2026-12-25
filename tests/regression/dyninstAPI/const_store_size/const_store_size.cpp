// Rewrite a program so that store_point begins with inserted code that does
//
//   var1 = VALUE1; var2 = VALUE2; var4 = VALUE4; var8 = VALUE8;
//
// run it, and let it check every variable and the guard after each. Each
// variable is given a scalar type of its size, so the stores have that size
// whether or not the mutatee has debug information.
//
// On x86, 'global = constant' used to be emitted as a 4-byte store of an
// immediate whatever the global's size, so the stores to var1 and var2
// overwrote their guards. var4 and var8 are controls.
//
// Usage: const_store_size <mutatee> <output directory>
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

  // Must match VALUE1 to VALUE8 in the program's source, test_binaries'
  // dyninstAPI/constStoreSize/src/const_store.c.
  struct sized_store {
    char const *name;
    unsigned size;
    unsigned long long value;
  };
  sized_store const kStores[] = {
      {"var1", 1, 0x81},
      {"var2", 2, 0x8283},
      {"var4", 4, 0x84858687},
      {"var8", 8, 0x88898a8b8c8d8e8fULL},
  };

  std::string basename(std::string const &path) {
    auto const slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
  }

  std::string dirname(std::string const &path) {
    auto const slash = path.rfind('/');
    return slash == std::string::npos ? "." : path.substr(0, slash);
  }

  // The variable 'name', given a scalar type of 'size' bytes.
  BPatch_variableExpr *find_variable(BPatch &bpatch, BPatch_image *image, char const *name,
                                     unsigned size) {
    BPatch_variableExpr *var = image->findVariable(name);
    if (!var) {
      std::cerr << "Cannot find " << name << '\n';
      return nullptr;
    }
    BPatch_type *type = bpatch.createScalar(name, static_cast<int>(size));
    if (!type || !var->setType(type)) {
      std::cerr << "Cannot give " << name << " a type of " << size << " bytes\n";
      return nullptr;
    }
    if (var->getSize() != size) {
      std::cerr << name << " has size " << var->getSize() << ", expected " << size << '\n';
      return nullptr;
    }
    return var;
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
  // BPatch_constExpr has no 1- or 2-byte form, and the type checker rejects a
  // long constant assigned to a narrower scalar.
  bpatch.setTypeChecking(false);
  BPatch_binaryEdit *edit = bpatch.openBinary(mutatee.c_str(), false);
  if (!edit) {
    std::cerr << "Cannot open " << mutatee << '\n';
    return EXIT_FAILURE;
  }
  BPatch_image *image = edit->getImage();

  std::vector<BPatch_function *> funcs;
  image->findFunction("store_point", funcs);
  if (funcs.size() != 1) {
    std::cerr << "Expected one function store_point, found " << funcs.size() << '\n';
    return EXIT_FAILURE;
  }
  std::vector<BPatch_point *> *entry = funcs[0]->findPoint(BPatch_entry);
  if (!entry || entry->empty()) {
    std::cerr << "No entry point in store_point\n";
    return EXIT_FAILURE;
  }

  // VALUE8 needs a long of 8 bytes.
  unsigned const max_size = sizeof(long);

  std::vector<BPatch_snippet *> stores;
  for (auto const &s : kStores) {
    if (s.size > max_size) {
      continue;
    }
    BPatch_variableExpr *var = find_variable(bpatch, image, s.name, s.size);
    if (!var) {
      return EXIT_FAILURE;
    }
    stores.push_back(new BPatch_arithExpr(BPatch_assign, *var,
                                          BPatch_constExpr(static_cast<long>(s.value))));
  }
  // An 8-byte variable copied to another: a load and a store of 8 bytes.
  if (max_size >= 8) {
    BPatch_variableExpr *source = find_variable(bpatch, image, "source8", 8);
    BPatch_variableExpr *copy = find_variable(bpatch, image, "copy8", 8);
    if (!source || !copy) {
      return EXIT_FAILURE;
    }
    stores.push_back(new BPatch_arithExpr(BPatch_assign, *copy, *source));
  }
  if (!edit->insertSnippet(BPatch_sequence(stores), *entry)) {
    std::cerr << "Cannot insert the stores at store_point's entry\n";
    return EXIT_FAILURE;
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
