#include "Architecture.h"
#include "InstructionCategories.h"
#include "InstructionDecoder.h"

#include <cstdlib>
#include <iostream>
#include <vector>

/*
 *  AMDGPUUsage, "Non-Kernel Functions"
 *
 *  A device function returns with s_setpc_b64 to the return address its
 *  caller left in s[30:31]. A setpc to any other pair is an indirect jump.
 *
 *  The encodings are the same on gfx908, gfx90a, gfx940 and gfx950.
 */

namespace di = Dyninst::InstructionAPI;

struct setpc_test {
  std::vector<unsigned char> bytes;
  char const *text;
  di::InsnCategory category;
};

static bool run(Dyninst::Architecture, std::vector<setpc_test> const &);

int main() {
  // clang-format off
  std::vector<setpc_test> const tests = {
    {{0x1e, 0x1d, 0x80, 0xbe}, "s_setpc_b64 s[30:31]", di::c_ReturnInsn},
    {{0x1c, 0x1d, 0x80, 0xbe}, "s_setpc_b64 s[28:29]", di::c_BranchInsn},
    {{0x10, 0x1d, 0x80, 0xbe}, "s_setpc_b64 s[16:17]", di::c_BranchInsn},
  };
  // clang-format on

  bool ok = run(Dyninst::Arch_amdgpu_gfx908, tests);

  if(!run(Dyninst::Arch_amdgpu_gfx90a, tests)) {
    ok = false;
  }
  if(!run(Dyninst::Arch_amdgpu_gfx940, tests)) {
    ok = false;
  }
  if(!run(Dyninst::Arch_amdgpu_gfx950, tests)) {
    ok = false;
  }
  return !ok ? EXIT_FAILURE : EXIT_SUCCESS;
}

bool run(Dyninst::Architecture arch, std::vector<setpc_test> const &tests) {
  bool failed = false;
  auto sarch = Dyninst::getArchitectureName(arch);
  std::clog << "Running tests for 'setpc' in " << sarch << " mode\n";
  for(auto const &t : tests) {
    di::InstructionDecoder d(t.bytes.data(), t.bytes.size(), arch);
    auto insn = d.decode();
    if(!insn.isValid()) {
      std::cerr << "Failed to decode '" << t.text << "' on " << sarch << '\n';
      failed = true;
      continue;
    }

    std::clog << "Verifying '" << insn.format() << "'\n";

    auto const category = insn.getCategory();
    if(category != t.category) {
      std::cerr << "'" << t.text << "' on " << sarch << ": category " << category
                << ", expected " << t.category << '\n';
      failed = true;
    }
  }
  return !failed;
}
