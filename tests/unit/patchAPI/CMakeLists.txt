include_guard(GLOBAL)

dyninst_add_test(
  patchAPI_call_sites
  TYPE unit
  SOURCE_FILES call-sites.cpp
  DEPS patchAPI parseAPI
)
