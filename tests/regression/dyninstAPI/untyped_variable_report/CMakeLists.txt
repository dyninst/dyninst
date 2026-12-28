include_guard(GLOBAL)

dyninst_add_test_executable(
  untyped_variable_report
  SOURCE_FILES untyped_variable_report.cpp
  DEPS dyninstAPI
  REQUIRES native
)

# The program is prebuilt and has no debug information, so none of its
# variables has a type. The test generates code for it, so it takes the
# program of the host's architecture.
set(_dir "${DYNINST_TEST_BINARIES_DIR}/dyninstAPI/untypedVariableSize")
foreach(_arch x86_64 aarch64 ppc64le)
  dyninst_add_test(
    dyninstAPI_untyped_variable_report_${_arch}
    TYPE regression
    COMMAND
      untyped_variable_report "${_dir}/${_arch}/untyped_vars"
      "${CMAKE_CURRENT_BINARY_DIR}/rewritten_${_arch}"
    REQUIRES host:${_arch} native test_binaries
    PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
  )
endforeach()
