#include "JumpTableBases.h"

#include <algorithm>

#include "CodeObject.h"
#include "CodeSource.h"
#include "Parser.h"

namespace Dyninst { namespace ParseAPI {

namespace {

std::vector<Address> scan(CodeSource const &cs) {
  switch(cs.getArch()) {
    case Arch_x86_64:
      return scanJumpTableBasesX86_64(cs);
    default:
      // aarch64 (adrp + add), ppc64 (addis + addi from the TOC) and riscv64 (auipc + addi)
      // load a table base with two instructions, which have no scan yet
      return {};
  }
}

}

Address JumpTableBases::next(Address addr) const {
  std::call_once(once_, [this]() {
    bases_ = scan(*cs_);
    std::sort(bases_.begin(), bases_.end());
    bases_.erase(std::unique(bases_.begin(), bases_.end()), bases_.end());
  });
  auto const it{std::upper_bound(bases_.begin(), bases_.end(), addr)};
  return it == bases_.end() ? Dyninst::ADDRESS_INVALID : *it;
}

// Names the architectures that scan() has a case for
bool JumpTableBases::hasScan() const {
  switch(cs_->getArch()) {
    case Arch_x86_64:
      return true;
    default:
      return false;
  }
}

JumpTableBases const &jumpTableBases(CodeObject const &co) {
  return co.parser->tableBases();
}

}}
