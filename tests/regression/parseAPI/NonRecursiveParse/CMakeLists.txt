include_guard(GLOBAL)

dyninst_add_test_executable(
  non_recursive_parse
  SOURCE_FILES non_recursive_parse.cpp
  DEPS parseAPI
)

# The parsed programs are prebuilt, so that the compiler and options of this
# build cannot remove or inline the functions the test looks for.
set(_dir "${DYNINST_TEST_BINARIES_DIR}/parseAPI/nonRecursiveParse")
foreach(_arch x86_64 aarch64 ppc64le)
  dyninst_add_test(
    parseAPI_non_recursive_parse_${_arch}
    TYPE regression
    COMMAND non_recursive_parse "${_dir}/${_arch}/nonrec"
    REQUIRES test_binaries
  )
endforeach()
