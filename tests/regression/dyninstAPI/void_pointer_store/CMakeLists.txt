include_guard(GLOBAL)

dyninst_add_test_executable(void_pointer_store_mutatee SOURCE_FILES mutatee.c)

# The test runs the rewritten mutatee, so the generated code must be for the
# host.
dyninst_add_test(
  dyninstAPI_void_pointer_store
  TYPE regression
  SOURCE_FILES void_pointer_store.cpp
  DEPS dyninstAPI
  ARGS $<TARGET_FILE:void_pointer_store_mutatee> ${CMAKE_CURRENT_BINARY_DIR}/rewritten
  REQUIRES dynamic native
  PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
if(TARGET dyninstAPI_void_pointer_store)
  add_dependencies(dyninstAPI_void_pointer_store dyninstAPI_RT)
endif()
