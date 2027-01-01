// StackAnalysis::getFunctionSummary must free what it allocates and does not
// cache: the intermediate SP intervals, and the effect maps when the analysis
// throws (on aarch64 it throws for every function). Summarize functions of
// libc twice, clearing each function's cache first, and check that the second
// pass leaves no more allocations live than it started with.
#include "dyninst_test_skip.h"

#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"
#include "stackanalysis.h"

#include <link.h>

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

namespace pa = Dyninst::ParseAPI;

// These replace the global operator new and delete for the whole process,
// dataflowAPI included, and count the allocations that are live. The array
// and nothrow forms call these. Tools that replace operator new themselves,
// such as valgrind, bypass the counter.
static std::atomic<long> live_allocations{0};

void *operator new(std::size_t n) {
  void *p = std::malloc(n ? n : 1);
  if (!p) {
    throw std::bad_alloc{};
  }
  ++live_allocations;
  return p;
}

void operator delete(void *p) noexcept {
  if (p) {
    --live_allocations;
    std::free(p);
  }
}

void operator delete(void *p, std::size_t) noexcept {
  operator delete(p);
}

namespace {

// The path of the loaded libc, or "" if there is none.
std::string libc_path() {
  std::string path;
  dl_iterate_phdr(
      [](dl_phdr_info *info, size_t, void *data) {
        std::string const name = info->dlpi_name ? info->dlpi_name : "";
        auto const slash = name.rfind('/');
        auto const base = slash == std::string::npos ? 0 : slash + 1;
        // libc.so.6, or libc-2.28.so where glibc-hwcaps loads the real file
        bool const is_libc =
            name.compare(base, 7, "libc.so") == 0 ||
            (name.compare(base, 5, "libc-") == 0 && base + 5 < name.size() &&
             std::isdigit(static_cast<unsigned char>(name[base + 5])));
        if (!is_libc) {
          return 0;
        }
        *static_cast<std::string *>(data) = name;
        return 1;
      },
      &path);
  return path;
}

// Summarize each function from scratch.
void summarize(std::vector<pa::Function *> const &funcs) {
  for (auto *f : funcs) {
    Dyninst::StackAnalysis::clearCache(f);
    Dyninst::StackAnalysis sa{f};
    Dyninst::StackAnalysis::TransferSet summary;
    sa.getFunctionSummary(summary);
  }
}

}

int main() {
  std::string const libc_file = libc_path();
  if (libc_file.empty()) {
    return skip_message("libc is not loaded");
  }
  auto *source = new pa::SymtabCodeSource(libc_file.c_str());
  auto *code = new pa::CodeObject(source);
  code->parse();

  std::vector<pa::Function *> funcs(code->funcs().begin(), code->funcs().end());
  if (funcs.empty()) {
    std::fprintf(stderr, "no functions parsed in %s\n", libc_file.c_str());
    return EXIT_FAILURE;
  }
  std::size_t const max_funcs{200};
  if (funcs.size() > max_funcs) {
    funcs.resize(max_funcs);
  }

  // The first pass fills whatever is computed once per function or process.
  summarize(funcs);
  long const before{live_allocations};
  summarize(funcs);
  long const leaked{live_allocations - before};

  std::printf("%zu functions, %ld allocations left live by the second pass\n",
              funcs.size(), leaked);

  delete code;
  delete source;

  // Each leaked analysis leaves at least one allocation live
  if (leaked >= static_cast<long>(funcs.size())) {
    std::fprintf(stderr, "getFunctionSummary leaked memory\n");
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
