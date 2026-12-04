// Checks parse_riscv_extensions, which reads the extensions and their versions
// from a riscv64 object's Tag_RISCV_arch string.
//
// The first three strings are the Tag_RISCV_arch of riscv64 binaries in
// dyninst/test_binaries, as readelf -A prints them.  The rest are made up, to
// reach what a linker doesn't write.
#include "symtabAPI/src/riscv_extensions.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

using Version = std::pair<int, int>;

struct Case {
  char const *name;
  std::string arch;
  bool ok;
  std::size_t count;  // extensions read
  std::vector<std::pair<std::string, Version>> has;
};

}

int main()
{
  // clang-format off
  std::vector<Case> const cases{
    // dyninstAPI/findMain/riscv64/dyn.nopie.nostripped
    {"rv64gc", "rv64i2p0_m2p0_a2p0_f2p0_d2p0_c2p0", true, 6,
     {{"rv64i", {2, 0}}, {"m", {2, 0}}, {"a", {2, 0}}, {"f", {2, 0}}, {"d", {2, 0}},
      {"c", {2, 0}}}},
    // symtabAPI/plt_stubs/riscv64/dyn.zicfilp
    {"Zicfilp toolchain",
     "rv64i2p0_m2p0_a2p0_f2p0_d2p0_c2p0_zmmul1p0_zaamo1p0_zalrsc1p0_zca1p0_zcd1p0", true, 11,
     {{"rv64i", {2, 0}}, {"zmmul", {1, 0}}, {"zcd", {1, 0}}}},
    // symtabAPI/plt_stubs/riscv64/dyn: names with digits in them
    {"names with digits",
     "rv64i2p1_m2p0_a2p1_f2p2_d2p2_c2p0_b1p0_v1p0_zic64b1p0_zicbom1p0_zicbop1p0_zicboz1p0_"
     "ziccamoa1p0_ziccif1p0_zicclsm1p0_ziccrse1p0_zicntr2p0_zicond1p0_zicsr2p0_zifencei2p0_"
     "zihintntl1p0_zihintpause2p0_zihpm2p0_zimop1p0_zmmul1p0_za64rs1p0_zaamo1p0_zalrsc1p0_"
     "zawrs1p0_zfa1p0_zfhmin1p0_zca1p0_zcb1p0_zcd1p0_zcmop1p0_zba1p0_zbb1p0_zbs1p0_zkt1p0_"
     "zvbb1p0_zve32f1p0_zve32x1p0_zve64d1p0_zve64f1p0_zve64x1p0_zvfhmin1p0_zvkb1p0_zvkt1p0_"
     "zvl128b1p0_zvl32b1p0_zvl64b1p0_supm1p0", true, 52,
     {{"rv64i", {2, 1}}, {"f", {2, 2}}, {"zic64b", {1, 0}}, {"za64rs", {1, 0}},
      {"zve32f", {1, 0}}, {"zvl128b", {1, 0}}, {"zicntr", {2, 0}}, {"supm", {1, 0}}}},

    {"rv32e base", "rv32e2p0_c2p0", true, 2,
     {{"rv32e", {2, 0}}, {"c", {2, 0}}}},
    {"base only", "rv64i2p1", true, 1,
     {{"rv64i", {2, 1}}}},
    {"multi-digit versions", "rv64i20p13_zfoo123p45", true, 2,
     {{"rv64i", {20, 13}}, {"zfoo", {123, 45}}}},

    // Rejected outright: nothing is read.
    {"empty", "", false, 0, {}},
    {"no base ISA", "x86_64", false, 0, {}},

    // A token that can't be read is skipped; the others are still read.
    {"trailing underscore", "rv64i2p1_m2p0_", true, 2,
     {{"rv64i", {2, 1}}, {"m", {2, 0}}}},
    {"no version", "rv64i2p1_m_a2p1", true, 2,
     {{"rv64i", {2, 1}}, {"a", {2, 1}}}},
    {"no major version", "rv64i2p1_mp0_a2p1", true, 2,
     {{"rv64i", {2, 1}}, {"a", {2, 1}}}},
    {"no minor version", "rv64i2p1_m2p_a2p1", true, 2,
     {{"rv64i", {2, 1}}, {"a", {2, 1}}}},
    {"no name", "rv64i2p1_2p0_a2p1", true, 2,
     {{"rv64i", {2, 1}}, {"a", {2, 1}}}},
    {"version too long for an int", "rv64i2p1_m1234567890p0_a2p1", true, 2,
     {{"rv64i", {2, 1}}, {"a", {2, 1}}}},
  };
  // clang-format on

  int failures{0};
  for (auto const &c : cases)  {
    std::map<std::string, Version> exts;
    bool const ok{Dyninst::SymtabAPI::parse_riscv_extensions(c.arch, exts)};
    bool good{ok == c.ok && exts.size() == c.count};
    for (auto const &h : c.has)  {
      auto e = exts.find(h.first);
      if (e == exts.end() || e->second != h.second)  {
        std::printf("FAIL %s: %s is ", c.name, h.first.c_str());
        if (e == exts.end())  {
          std::printf("missing");
        }  else  {
          std::printf("%dp%d", e->second.first, e->second.second);
        }
        std::printf(", expected %dp%d\n", h.second.first, h.second.second);
        good = false;
      }
    }
    if (ok != c.ok || exts.size() != c.count)  {
      std::printf("FAIL %s: returned %s with %zu extensions, expected %s with %zu\n", c.name,
                  ok ? "true" : "false", exts.size(), c.ok ? "true" : "false", c.count);
    }
    if (!good)  {
      failures++;
    }
  }
  std::printf("%d of %zu cases failed\n", failures, cases.size());
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
