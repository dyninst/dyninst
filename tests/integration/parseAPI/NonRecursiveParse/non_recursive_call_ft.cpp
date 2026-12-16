/*
 * A non-recursive parse does not follow call edges, so a callee may have no
 * Function when the call's fallthrough is handled. Parse a caller from an
 * in-memory CodeSource that has a hint for the caller only, and check that
 * only the caller is parsed, that its call keeps its fallthrough, and that
 * the callee has no Function.
 */
#include "CFG.h"
#include "CodeObject.h"
#include "CodeSource.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace pa = Dyninst::ParseAPI;

namespace {

constexpr Dyninst::Address base = 0x1000;
constexpr Dyninst::Address caller_addr = 0x1000;
constexpr int caller_size = 9;
constexpr Dyninst::Address call_ft_addr = 0x1005;
constexpr Dyninst::Address callee_addr = 0x1010;

// x86_64 code. ParseAPI builds every architecture's decoder and adapter, so
// this parses on any host.
constexpr std::uint8_t code[] = {
    // caller:
    0xe8, 0x0b, 0x00, 0x00, 0x00, // 0x1000  call 0x1010
    0x83, 0xc0, 0x01,             // 0x1005  add  $1, %eax
    0xc3,                         // 0x1008  ret
    0xcc, 0xcc, 0xcc, 0xcc,       // 0x1009  int3 padding
    0xcc, 0xcc, 0xcc,
    // callee:
    0xb8, 0x2a, 0x00, 0x00, 0x00, // 0x1010  mov  $42, %eax
    0xc3,                         // 0x1015  ret
};

bool in_code(Dyninst::Address a) { return a >= base && a < base + sizeof(code); }

void *ptr_to(Dyninst::Address a) {
  if (!in_code(a)) {
    return nullptr;
  }
  return const_cast<std::uint8_t *>(code + (a - base));
}

class buffer_region : public pa::CodeRegion {
public:
  void *getPtrToInstruction(const Dyninst::Address a) const override { return ptr_to(a); }
  void *getPtrToData(const Dyninst::Address a) const override { return ptr_to(a); }
  unsigned int getAddressWidth() const override { return 8; }
  bool isCode(const Dyninst::Address a) const override { return in_code(a); }
  bool isData(const Dyninst::Address) const override { return false; }
  bool isReadOnly(const Dyninst::Address) const override { return true; }
  Dyninst::Address offset() const override { return base; }
  Dyninst::Address length() const override { return sizeof(code); }
  Dyninst::Architecture getArch() const override { return Dyninst::Arch_x86_64; }
  Dyninst::Address low() const override { return base; }
  Dyninst::Address high() const override { return base + sizeof(code); }
};

class buffer_source : public pa::CodeSource {
public:
  buffer_source() {
    addRegion(region);
    _hints.push_back(pa::Hint(caller_addr, caller_size, region, "caller"));
  }
  void *getPtrToInstruction(const Dyninst::Address a) const override { return ptr_to(a); }
  void *getPtrToData(const Dyninst::Address a) const override { return ptr_to(a); }
  unsigned int getAddressWidth() const override { return 8; }
  bool isCode(const Dyninst::Address a) const override { return in_code(a); }
  bool isData(const Dyninst::Address) const override { return false; }
  bool isReadOnly(const Dyninst::Address) const override { return true; }
  Dyninst::Address offset() const override { return base; }
  Dyninst::Address length() const override { return sizeof(code); }
  Dyninst::Architecture getArch() const override { return Dyninst::Arch_x86_64; }

  // Owned by CodeSource, which deletes its regions.
  buffer_region *region = new buffer_region;
};

}

int main() {
  buffer_source source;
  constexpr bool ignore_parse = true;
  pa::CodeObject co(&source, nullptr, nullptr, false, ignore_parse);
  constexpr bool recursive = false;
  co.parse(caller_addr, recursive);

  pa::Function *caller = co.findFuncByEntry(source.region, caller_addr);
  if (!caller || !caller->parsed()) {
    std::fprintf(stderr, "The caller was not parsed\n");
    return EXIT_FAILURE;
  }
  if (co.findFuncByEntry(source.region, callee_addr)) {
    std::fprintf(stderr, "The callee has a Function, so the parse was recursive\n");
    return EXIT_FAILURE;
  }

  int call_ft = 0;
  for (auto *b : caller->blocks()) {
    for (auto *e : b->targets()) {
      if (e->type() == pa::CALL_FT && e->trg_addr() == call_ft_addr) {
        ++call_ft;
      }
    }
  }
  if (call_ft != 1) {
    std::fprintf(stderr, "Expected 1 call fallthrough edge to %#lx, found %d\n",
                 static_cast<unsigned long>(call_ft_addr), call_ft);
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
