include_guard(GLOBAL)

# The test rewrites the mutatee and runs the rewritten copy.
dyninst_add_test_executable(
  stringConstant_mutatee
  SOURCE_FILES stringConstant_mutatee.c
  REQUIRES native
)
if(TARGET stringConstant_mutatee)
  # The rewritten mutatee calls probe through its dynamic symbol table on aarch64
  # (#2654). Remove this once #2654 is fixed, so that the test covers a call to
  # a function that isn't exported.
  set_target_properties(stringConstant_mutatee PROPERTIES ENABLE_EXPORTS ON)
endif()

dyninst_add_test(
  dyninstAPI_stringConstant_test
  TYPE regression
  SOURCE_FILES stringConstant.cpp
  DEPS dyninstAPI
  ARGS $<TARGET_FILE:stringConstant_mutatee> $<TARGET_FILE_DIR:dyninstAPI_RT>
  REQUIRES native
  PROPERTIES TIMEOUT 120 ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
