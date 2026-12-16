include_guard(GLOBAL)

dyninst_add_test(
  parseAPI_non_recursive_call_ft
  TYPE integration
  SOURCE_FILES non_recursive_call_ft.cpp
  DEPS parseAPI
)
