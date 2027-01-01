// Rewrite a program built with GCC's -fipa-ra so that inserted code calls a
// function that overwrites every caller-saved register, run it, and let it
// check that the values its functions keep in caller-saved registers across
// calls survive. See mutatee.c for the program. The calls are inserted
//
//   - at the entry of bump_static, bump_hidden and bump_global, whose callers
//     keep their arguments in caller-saved registers across the call;
//   - before the call to bump in keep_static and keep_global, which keep
//     values in registers a call doesn't read across that call;
//   - before the call to bump in keep_fp_before, and at the entry of bump_fp
//     and relay, whose callers keep doubles in %xmm0-%xmm15 across the call.
//
// Liveness reports those registers dead at these points, so the tramp must
// save every caller-saved register the inserted code writes.
//
// Usage: ipa_ra <mutatee> <output directory>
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

  BPatch_function *find_function(BPatch_image *image, char const *name) {
    std::vector<BPatch_function *> funcs;
    image->findFunction(name, funcs);
    if (funcs.size() != 1) {
      std::cerr << "Expected one function " << name << ", found " << funcs.size() << '\n';
      return nullptr;
    }
    return funcs[0];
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

  BPatch_function *clobber = find_function(image, "clobber");
  if (!clobber) {
    return EXIT_FAILURE;
  }
  std::vector<BPatch_snippet *> no_args;
  BPatch_funcCallExpr call_clobber(*clobber, no_args);

  for (char const *name : {"bump_static", "bump_hidden", "bump_global", "bump_fp", "relay"}) {
    BPatch_function *func = find_function(image, name);
    if (!func) {
      return EXIT_FAILURE;
    }
    std::vector<BPatch_point *> *entries = func->findPoint(BPatch_entry);
    if (!entries || entries->empty()) {
      std::cerr << "No entry point in " << name << '\n';
      return EXIT_FAILURE;
    }
    if (!edit->insertSnippet(call_clobber, *entries)) {
      std::cerr << "Cannot insert the call at " << name << "'s entry\n";
      return EXIT_FAILURE;
    }
  }

  for (char const *name : {"keep_static", "keep_global", "keep_fp_before"}) {
    BPatch_function *func = find_function(image, name);
    if (!func) {
      return EXIT_FAILURE;
    }
    std::vector<BPatch_point *> *calls = func->findPoint(BPatch_subroutine);
    if (!calls || calls->size() != 1) {
      std::cerr << "Expected one call in " << name << ", found "
                << (calls ? calls->size() : 0) << '\n';
      return EXIT_FAILURE;
    }
    if (!edit->insertSnippet(call_clobber, *calls, BPatch_callBefore)) {
      std::cerr << "Cannot insert the call before " << name << "'s call\n";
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
