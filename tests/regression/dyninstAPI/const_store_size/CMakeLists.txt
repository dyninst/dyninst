include_guard(GLOBAL)

dyninst_add_test_executable(
  const_store_size
  SOURCE_FILES const_store_size.cpp
  DEPS dyninstAPI
  REQUIRES native
)
if(TARGET const_store_size)
  add_dependencies(const_store_size dyninstAPI_RT)
endif()

# The program is prebuilt, so its layout does not depend on the compiler and
# options of this build. The test runs the rewritten program, so it takes the
# program of the host's architecture.
set(_dir "${DYNINST_TEST_BINARIES_DIR}/dyninstAPI/constStoreSize")
foreach(_arch x86_64 aarch64 ppc64le)
  dyninst_add_test(
    dyninstAPI_const_store_size_${_arch}
    TYPE regression
    COMMAND
      const_store_size "${_dir}/${_arch}/const_store"
      "${CMAKE_CURRENT_BINARY_DIR}/rewritten_${_arch}"
    REQUIRES host:${_arch} native test_binaries
    PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
  )
endforeach()
