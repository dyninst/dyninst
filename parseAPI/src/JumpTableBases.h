#ifndef PARSEAPI_JUMP_TABLE_BASES_H
#define PARSEAPI_JUMP_TABLE_BASES_H

#include <mutex>
#include <vector>

#include "dyntypes.h"

namespace Dyninst { namespace ParseAPI {

class CodeObject;
class CodeSource;

/*
 * The addresses that the code loads as the base of a jump table.
 *
 * A read of a jump table whose index has no bound runs on until an entry is not code, and
 * so into the table that follows it, whose entries are relative to that table's own base.
 * Such a read ends before the next base.  The bases come from one scan of the code, done
 * when they are first asked for, so the answer does not depend on the order of the parse.
 *
 * Each architecture scans for the instructions its compilers load a table base with; one
 * without a scan has no bases, and its reads are not cut.
 */
class JumpTableBases {
public:
  explicit JumpTableBases(CodeSource const &cs) : cs_{&cs} {}

  // The lowest base above addr; Dyninst::ADDRESS_INVALID if there is none
  Address next(Address addr) const;

  // Whether the architecture has a scan.  Without one a read without a bound has no end
  // but the first entry that is not code.
  bool hasScan() const;

private:
  CodeSource const *cs_;
  mutable std::once_flag once_;
  mutable std::vector<Address> bases_;
};

// The table bases loaded by the code of cs, in any order and with duplicates
std::vector<Address> scanJumpTableBasesX86_64(CodeSource const &cs);

// The table bases of the code object, which its parser holds
JumpTableBases const &jumpTableBases(CodeObject const &co);

}}

#endif
