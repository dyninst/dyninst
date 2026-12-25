include_guard(GLOBAL)

# The programs are only parsed, so each can be checked on every host. Their
# variables are defined in assembly and they are built without -g, so no
# variable has type information.
# Opening a program for rewriting looks for the runtime library, which is not
# used. Builds without a 32-bit one report that for the i386 program.
dyninst_add_test_executable(
  untyped_variable_size
  SOURCE_FILES untyped_variable_size.cpp
  DEPS dyninstAPI
)

set(_dir "${DYNINST_TEST_BINARIES_DIR}/dyninstAPI/untypedVariableSize")
foreach(_arch x86_64 i386 aarch64 ppc64le)
  dyninst_add_test(
    dyninstAPI_untyped_variable_size_${_arch}
    TYPE regression
    COMMAND untyped_variable_size "${_dir}/${_arch}/untyped_vars"
    REQUIRES test_binaries
    PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
  )
endforeach()
