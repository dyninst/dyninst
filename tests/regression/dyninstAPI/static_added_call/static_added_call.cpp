// Rewrite a static program so that it calls a function of an archive the
// rewriter links into it, run it, and check that the call worked.
//
// The archive's function, added_check, calls getenv (the program's libc) and
// record (the program's own function). Linking the archive into a static
// program leaves its code and the program's code in one executable. On
// ppc64le the two have different TOCs, so each call out of the archive must
// switch r2 to the program's TOC and restore it afterwards; without that the
// callee reads its globals through the archive's TOC and crashes.
//
// Usage: static_added_call <mutatee> <archive> <output directory>
// DYNINSTAPI_RT_LIB names the runtime library.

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
#include "BPatch_object.h"
#include "BPatch_point.h"
#include "BPatch_snippet.h"

namespace {

  std::string basename(std::string const &path) {
    auto const slash{path.rfind('/')};
    return slash == std::string::npos ? path : path.substr(slash + 1);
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

  // Run 'exe' with DYNINST_STATIC_ADDED_CALL=ok; true if it exits with 0.
  bool run(std::string const &exe) {
    pid_t const pid{fork()};
    if (pid < 0) {
      std::cerr << "fork: " << std::strerror(errno) << '\n';
      return false;
    }
    if (pid == 0) {
      setenv("DYNINST_STATIC_ADDED_CALL", "ok", 1);
      execl(exe.c_str(), exe.c_str(), static_cast<char *>(nullptr));
      _exit(127);
    }
    int status{0};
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
  if (argc != 4) {
    std::cerr << "Usage: " << argv[0] << " <mutatee> <archive> <output directory>\n";
    return EXIT_FAILURE;
  }
  std::string const mutatee{argv[1]};
  std::string const archive{argv[2]};
  std::string const outdir{argv[3]};

  BPatch bpatch;
  BPatch_binaryEdit *edit{bpatch.openBinary(mutatee.c_str(), false)};
  if (!edit) {
    std::cerr << "Failed to open " << mutatee << '\n';
    return EXIT_FAILURE;
  }
  if (!edit->isStaticExecutable()) {
    std::cerr << mutatee << " is not a static executable\n";
    return EXIT_FAILURE;
  }
  BPatch_object *added{edit->loadLibrary(archive.c_str())};
  if (!added) {
    std::cerr << "Failed to link " << archive << " into " << mutatee << '\n';
    return EXIT_FAILURE;
  }

  BPatch_image *image{edit->getImage()};
  BPatch_function *main_func{find_function(image, "main")};
  if (!main_func) {
    return EXIT_FAILURE;
  }
  std::vector<BPatch_function *> found;
  added->findFunction("added_check", found, false, false, true, true);
  if (found.size() != 1) {
    std::cerr << "Expected one function added_check in " << archive << ", found "
              << found.size() << '\n';
    return EXIT_FAILURE;
  }
  BPatch_function *added_check{found[0]};
  std::vector<BPatch_point *> *entry{main_func->findPoint(BPatch_entry)};
  if (!entry || entry->empty()) {
    std::cerr << "No entry point for main\n";
    return EXIT_FAILURE;
  }

  std::vector<BPatch_snippet *> no_args;
  BPatch_funcCallExpr call(*added_check, no_args);
  if (!edit->insertSnippet(call, *entry)) {
    std::cerr << "Failed to insert the call to added_check\n";
    return EXIT_FAILURE;
  }

  if (mkdir(outdir.c_str(), 0755) != 0 && errno != EEXIST) {
    std::cerr << "mkdir " << outdir << ": " << std::strerror(errno) << '\n';
    return EXIT_FAILURE;
  }
  std::string const rewritten{outdir + "/" + basename(mutatee)};
  if (!edit->writeFile(rewritten.c_str())) {
    std::cerr << "Failed to write " << rewritten << '\n';
    return EXIT_FAILURE;
  }

  return run(rewritten) ? EXIT_SUCCESS : EXIT_FAILURE;
}
