include_guard(GLOBAL)

# A jump-table index read after a call: the bound must forget the registers the
# callee may write and keep the ones it must preserve (#2699).
dyninst_add_test_executable(
  JumpTableCallReturn
  SOURCE_FILES jumpTargets.cpp
  DEPS parseAPI
  REQUIRES test_binaries
)
set(_fpath "${DYNINST_TEST_BINARIES_DIR}/parseAPI/JumpTableCases")

foreach(_arch x86_64 aarch64)
  # The index is the callee's return value; the constant the register held before
  # the call must not bound it.
  dyninst_add_test(
    parseAPI_JumpTableCallReturn_call_return_${_arch}
    TYPE regression
    COMMAND JumpTableCallReturn "${_fpath}/${_arch}/call_return.so" f 4
    REQUIRES test_binaries
  )

  # The index is in a callee-saved register; its bound from before the call holds.
  dyninst_add_test(
    parseAPI_JumpTableCallReturn_callee_saved_${_arch}
    TYPE regression
    COMMAND JumpTableCallReturn "${_fpath}/${_arch}/callee_saved.so" f 4
    REQUIRES test_binaries
  )
endforeach()
