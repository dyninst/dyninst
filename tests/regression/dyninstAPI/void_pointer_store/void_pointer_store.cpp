// Rewrite a program so that code inserted at the entry of its main stores and
// loads through a pointer whose type is 'void *', run it, and let it check
// both accesses:
//
//   *pointer = source;
//   loaded = *pointer;
//
// What a 'void *' points to has no size, so the store and the load have a
// size of 0. The code generator must give them the size of an address; the
// x86-64 emitter emitted no instruction for size 0, without a report.
//
// The tool sets the variables' types, so the test does not depend on the
// mutatee's debug information.
//
// Usage: void_pointer_store <mutatee> <output directory>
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

  std::string basename(std::string const &path) {
    auto const slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
  }

  std::string dirname(std::string const &path) {
    auto const slash = path.rfind('/');
    return slash == std::string::npos ? "." : path.substr(0, slash);
  }

  // The mutatee's variable 'name', given the type 'type_name', which must
  // have 'size' bytes.
  BPatch_variableExpr *find_variable(BPatch_image *image, char const *name, char const *type_name,
                                     unsigned size) {
    BPatch_variableExpr *const var = image->findVariable(name);
    if (!var) {
      std::cerr << "Cannot find the variable " << name << '\n';
      return nullptr;
    }
    BPatch_type *const type = image->findType(type_name);
    if (!type) {
      std::cerr << "No type named " << type_name << '\n';
      return nullptr;
    }
    if (type->getSize() != size) {
      std::cerr << "The type " << type_name << " has " << type->getSize() << " bytes, expected "
                << size << '\n';
      return nullptr;
    }
    if (!var->setType(type)) {
      std::cerr << "Cannot set the type of " << name << '\n';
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

  char const *const rt = std::getenv("DYNINSTAPI_RT_LIB");
  if (!rt) {
    std::cerr << "DYNINSTAPI_RT_LIB is not set\n";
    return EXIT_FAILURE;
  }

  BPatch bpatch;
  BPatch_binaryEdit *const edit = bpatch.openBinary(mutatee.c_str(), false);
  if (!edit) {
    std::cerr << "Cannot open " << mutatee << '\n';
    return EXIT_FAILURE;
  }
  BPatch_image *const image = edit->getImage();

  BPatch_variableExpr *const pointer = find_variable(image, "pointer", "void *", sizeof(void *));
  BPatch_variableExpr *const source = find_variable(image, "source", "long", sizeof(long));
  BPatch_variableExpr *const loaded = find_variable(image, "loaded", "long", sizeof(long));
  if (!pointer || !source || !loaded) {
    return EXIT_FAILURE;
  }

  BPatch_arithExpr through_pointer(BPatch_deref, *pointer);
  if (!through_pointer.getType() || through_pointer.getType()->getSize() != 0) {
    std::cerr << "The dereference of a void pointer does not have size 0\n";
    return EXIT_FAILURE;
  }
  BPatch_arithExpr store(BPatch_assign, through_pointer, *source);
  BPatch_arithExpr load(BPatch_assign, *loaded, through_pointer);
  std::vector<BPatch_snippet *> accesses{&store, &load};

  std::vector<BPatch_function *> functions;
  image->findFunction("main", functions);
  std::vector<BPatch_point *> *const entry =
      functions.size() == 1 ? functions[0]->findPoint(BPatch_entry) : nullptr;
  if (!entry || entry->size() != 1) {
    std::cerr << "Cannot find the entry of main\n";
    return EXIT_FAILURE;
  }
  if (!edit->insertSnippet(BPatch_sequence(accesses), *entry)) {
    std::cerr << "Cannot insert the accesses at the entry of main\n";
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
