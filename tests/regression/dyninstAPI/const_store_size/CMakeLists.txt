include_guard(GLOBAL)

dyninst_add_test_executable(
  const_store_size_mutatee
  SOURCE_FILES mutatee.c
  REQUIRES native
)
if(TARGET const_store_size_mutatee)
  # Link-time optimization makes globals local, which findVariable cannot find.
  set_target_properties(
    const_store_size_mutatee
    PROPERTIES INTERPROCEDURAL_OPTIMIZATION OFF
  )
endif()

# The test runs the rewritten mutatee, so the generated code must be for the
# host.
dyninst_add_test(
  dyninstAPI_const_store_size
  TYPE regression
  SOURCE_FILES const_store_size.cpp
  DEPS dyninstAPI
  ARGS $<TARGET_FILE:const_store_size_mutatee> ${CMAKE_CURRENT_BINARY_DIR}/rewritten
  REQUIRES native
  PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
if(TARGET dyninstAPI_const_store_size)
  add_dependencies(dyninstAPI_const_store_size dyninstAPI_RT)
endif()
