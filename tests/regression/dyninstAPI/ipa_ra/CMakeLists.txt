include_guard(GLOBAL)

# The mutatee overwrites x86_64 registers in assembly. The test needs GCC's
# -fipa-ra, which is on at -O2; set both so that the build type does not
# matter. -fno-ipa-icf keeps GCC from merging the functions, whose bodies are
# identical, into one. -fno-tree-vectorize keeps the sixteen doubles of each
# keep_fp_* function in sixteen %xmm registers instead of packing them. Other compilers build the same program, and it passes
# trivially.
dyninst_add_test_executable(ipa_ra_mutatee SOURCE_FILES mutatee.c REQUIRES host:x86_64)
if(TARGET ipa_ra_mutatee)
  target_compile_options(
    ipa_ra_mutatee
    PRIVATE -O2 $<$<C_COMPILER_ID:GNU>:-fipa-ra> $<$<C_COMPILER_ID:GNU>:-fno-ipa-icf>
            $<$<C_COMPILER_ID:GNU>:-fno-tree-vectorize>
  )
  # The rewritten mutatee calls clobber through its dynamic symbol table.
  set_target_properties(ipa_ra_mutatee PROPERTIES ENABLE_EXPORTS ON)
endif()

# The test runs the rewritten mutatee, so the generated code must be for the
# host.
dyninst_add_test(
  dyninstAPI_ipa_ra
  TYPE regression
  SOURCE_FILES ipa_ra.cpp
  DEPS dyninstAPI
  ARGS $<TARGET_FILE:ipa_ra_mutatee> ${CMAKE_CURRENT_BINARY_DIR}/rewritten
  REQUIRES dynamic host:x86_64 native
  PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
if(TARGET dyninstAPI_ipa_ra)
  add_dependencies(dyninstAPI_ipa_ra dyninstAPI_RT)
endif()
