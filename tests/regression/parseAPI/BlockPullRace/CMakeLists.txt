include_guard(GLOBAL)

# The merge of two overlapping blocks of f1 must not take over a block that
# g is still parsing (issue 1674). The test holds the parser threads in
# ParseCallbacks to force that order, so it needs at least four of them. The
# library is x86-64 assembly, parsed, never run.
if(DYNINST_HOST_ARCH_X86_64)
  dyninst_add_library(block_pull_race SHARED pulled_block.S)
  set_target_properties(block_pull_race PROPERTIES LINKER_LANGUAGE C)
  target_link_options(block_pull_race PRIVATE -nostdlib)
endif()

dyninst_add_test(
  parseAPI_BlockPullRace
  TYPE regression
  SOURCE_FILES block_pull_race.cpp
  DEPS parseAPI Threads::Threads
  ARGS $<TARGET_FILE:block_pull_race>
  REQUIRES host:x86_64
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=4" TIMEOUT 120
)
