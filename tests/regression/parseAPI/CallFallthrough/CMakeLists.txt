include_guard(GLOBAL)

dyninst_add_test_executable(
  call_fallthrough
  SOURCE_FILES call_fallthrough.cpp
  DEPS parseAPI
)

# In this static ppc64le program, functions in __libc_freeres_fn call into
# .text. The fall-through edge after each such call stays in the caller, so
# the function's returns are reachable from its entry and it has exit blocks.
set(_multitoc "${DYNINST_TEST_BINARIES_DIR}/dyninstAPI/staticAddedCall/ppc64le/multitoc")
foreach(_func _nl_unload_domain free_derivation)
  dyninst_add_test(
    parseAPI_call_fallthrough_${_func}
    TYPE regression
    COMMAND call_fallthrough "${_multitoc}" ${_func}
    REQUIRES test_binaries
  )
endforeach()
