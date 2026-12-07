include_guard(GLOBAL)

# The functions are hand-written ppc64le, and the test runs the rewritten copy.
dyninst_add_test_executable(
  condReturnExit_mutatee
  SOURCE_FILES condReturnExit_mutatee.c
  REQUIRES host:ppc64le native
)

dyninst_add_test(
  dyninstAPI_condReturnExit_test
  TYPE regression
  SOURCE_FILES condReturnExit.cpp
  DEPS dyninstAPI
  ARGS $<TARGET_FILE:condReturnExit_mutatee> $<TARGET_FILE_DIR:dyninstAPI_RT>
  REQUIRES host:ppc64le native
  PROPERTIES TIMEOUT 120 ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
