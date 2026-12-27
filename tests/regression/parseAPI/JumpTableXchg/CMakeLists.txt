include_guard(GLOBAL)

# The index of each jump table passes through an xchg whose two assignments are
# both in the index slice (#2706). The analysis graph takes one of them, and it
# must be one the graph keeps. The xchg must exchange everything known about its
# operands, including their equality with a third register: in the *_stale
# cases the index is the operand that lost the checked value, so the jump has
# no bound and the table is read to its end.
dyninst_add_test_executable(
  JumpTableXchg
  SOURCE_FILES jtXchg.cpp
  DEPS parseAPI
  REQUIRES test_binaries
)
set(_fpath "${DYNINST_TEST_BINARIES_DIR}/parseAPI/JumpTableCases/x86_64")

dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_reg_first
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_reg_first.so" xchg_reg_first=5
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_reg_second
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_reg_second.so" xchg_reg_second=7
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_rax_in
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_rax_in.so" xchg_rax_in=3
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_rax_out
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_rax_out.so" xchg_rax_out=6
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_mem_into
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_mem_into.so" xchg_mem_into=9
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_mem_from
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_mem_from.so" xchg_mem_from=10
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_alias_out
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_alias_out.so" xchg_alias_out=11
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_alias_out32
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_alias_out32.so" xchg_alias_out32=13
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_alias_after
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_alias_after.so" xchg_alias_after=14
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_alias_stale
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_alias_stale.so" xchg_alias_stale=14
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableXchg_xchg_alias_after_stale
  TYPE regression
  COMMAND JumpTableXchg "${_fpath}/xchg_alias_after_stale.so" xchg_alias_after_stale=17
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
