include_guard(GLOBAL)

set(_targ jumpTableCases)
dyninst_add_test_executable(
  ${_targ}
  SOURCE_FILES jumpTableCases.cpp
  DEPS parseAPI
  REQUIRES test_binaries host:aarch64
)
set(_fpath "${DYNINST_TEST_BINARIES_DIR}/parseAPI/JumpTableCases/aarch64")

# Each binary has one function f whose 'br' dispatches through a table of eight
# entries to eight cases. The entry is loaded with ldrh (halfword_table), ldrb
# (byte_table) or ldrsw (word_table) after 'cmp w8, #7; b.hi', so the index has
# the bound [0,7]. halfword_table_masked computes the index with 'and w8, w0, #7'
# and has no compare.
foreach(_case halfword_table byte_table word_table halfword_table_masked)
  if(_case STREQUAL "halfword_table_masked")
    set(_fail_regex)
  else()
    set(_fail_regex FAIL_REGULAR_EXPRESSION "Cannot find bound")
  endif()
  dyninst_add_test(
    parseAPI_JumpTableCases_aarch64_${_case}
    TYPE regression
    COMMAND ${_targ} "${_fpath}/${_case}.so"
    REQUIRES test_binaries host:aarch64
    PROPERTIES ENVIRONMENT "DYNINST_DEBUG_PARSING=1" ${_fail_regex}
  )
endforeach()
