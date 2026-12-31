#include "JumpTableBases.h"

#include <cstdint>
#include <cstring>

#include "CodeSource.h"

namespace Dyninst { namespace ParseAPI {

/*
 * Compilers load the base of an x86_64 jump table with lea disp32(%rip), r64: a REX prefix
 * with W set (0x48-0x4f; X and B do not apply to rip-relative addressing), the opcode 8d,
 * a ModRM byte with mod=00 and rm=101, and the displacement.  The scan looks for that
 * pattern at every byte of the code regions, not only at instruction starts, which would
 * need the parse.  A match inside another instruction adds a base that no code loads; it
 * matters only if it falls inside a table that is read without a bound, which then ends
 * early.  Of the targets it keeps those that can start a table: 4-byte aligned, in
 * read-only data.
 */
std::vector<Address> scanJumpTableBasesX86_64(CodeSource const &cs) {
  constexpr unsigned char leaOpcode{0x8d};
  constexpr std::size_t leaSize{7};
  std::vector<Address> bases;
  for(CodeRegion *cr : cs.regions()) {
    if(!cr->isCode(cr->offset()) || cr->length() < leaSize) {
      continue;
    }
    auto const *bytes{static_cast<unsigned char const *>(cr->getPtrToInstruction(cr->offset()))};
    if(bytes == nullptr) {
      continue;
    }
    // The opcode is the second byte of the lea, so it can be anywhere from the second byte of
    // the region to the 6th byte from its end
    unsigned char const *const last{bytes + cr->length() - (leaSize - 1)};
    for(unsigned char const *p{bytes + 1}; p <= last; ++p) {
      p = static_cast<unsigned char const *>(
          std::memchr(p, leaOpcode, static_cast<std::size_t>(last - p) + 1));
      if(p == nullptr) {
        break;
      }
      if((p[-1] & 0xf8) != 0x48 || (p[1] & 0xc7) != 0x05) {
        continue;
      }
      std::int32_t disp{};
      std::memcpy(&disp, p + 2, sizeof disp);
      Address const nextInsn{cr->offset() + static_cast<Address>(p - bytes) + (leaSize - 1)};
      Address const target{nextInsn + static_cast<Address>(static_cast<std::int64_t>(disp))};
      if(target % 4 == 0 && cs.isReadOnly(target) && !cs.isCode(target)) {
        bases.push_back(target);
      }
    }
  }
  return bases;
}

}}
