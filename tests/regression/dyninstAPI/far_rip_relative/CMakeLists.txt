include_guard(GLOBAL)

# The mutatees are prebuilt x86_64 programs from test_binaries, so that their
# layout does not depend on the compiler and options of this build. Their
# functions that the test relies on are written in assembly.
set(_dir "${DYNINST_TEST_BINARIES_DIR}/dyninstAPI/farRipRelative/x86_64")

# The test rewrites the mutatee and runs the rewritten copy. Here the mutatee
# is a position-independent executable whose addresses start above 4 GiB, out
# of reach of a 32-bit absolute address.
dyninst_add_test(
  dyninstAPI_far_rip_relative
  TYPE regression
  SOURCE_FILES far_rip_relative.cpp
  DEPS dyninstAPI symtabAPI
  ARGS "${_dir}/far_rip_relative_mutatee" ${CMAKE_CURRENT_BINARY_DIR}/rewritten
  REQUIRES host:x86_64 native test_binaries
  PROPERTIES TIMEOUT 120 ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
if(TARGET dyninstAPI_far_rip_relative)
  add_dependencies(dyninstAPI_far_rip_relative dyninstAPI_RT)
endif()

# The same mutatee as a non-PIE executable, at the linker's default address.
dyninst_add_test(
  dyninstAPI_far_rip_relative_nopie
  TYPE regression
  COMMAND
    $<TARGET_FILE:dyninstAPI_far_rip_relative> "${_dir}/far_rip_relative_mutatee_nopie"
    ${CMAKE_CURRENT_BINARY_DIR}/rewritten_nopie
  REQUIRES host:x86_64 native test_binaries
  PROPERTIES TIMEOUT 120 ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)

# The same mutatee as a shared library linked at 0, loaded by
# far_rip_relative_host. The host has no run path, so that the test can make
# it load the rewritten library through LD_LIBRARY_PATH.
dyninst_add_test(
  dyninstAPI_far_rip_relative_shlib
  TYPE regression
  COMMAND
    $<TARGET_FILE:dyninstAPI_far_rip_relative> "${_dir}/libfar_rip_relative_shlib.so"
    ${CMAKE_CURRENT_BINARY_DIR}/rewritten_shlib "${_dir}/far_rip_relative_host"
  REQUIRES host:x86_64 native test_binaries
  PROPERTIES TIMEOUT 120 ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
