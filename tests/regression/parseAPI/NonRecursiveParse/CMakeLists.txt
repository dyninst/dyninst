include_guard(GLOBAL)

dyninst_add_test(
  parseAPI_non_recursive_parse
  TYPE regression
  SOURCE_FILES non_recursive_parse.cpp
  DEPS parseAPI
  # The test parses its own executable, which needs code generation for the
  # host.
  REQUIRES native
)
