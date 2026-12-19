include_guard(GLOBAL)

# A jump-table index bounded by a branch whose outcomes pass through a block that holds
# no instruction of the index slice: the bound must join the outcomes that reach the
# jump, and only those. The libraries are x86-64 assembly, parsed, never run.
if(DYNINST_HOST_ARCH_X86_64)
  foreach(_fixture rejoined_branch range_check loop_back)
    add_library(jump_table_rejoined_branch_${_fixture} SHARED ${_fixture}.S)
    set_target_properties(
      jump_table_rejoined_branch_${_fixture}
      PROPERTIES LINKER_LANGUAGE C
    )
    target_link_options(jump_table_rejoined_branch_${_fixture} PRIVATE -nostdlib)
  endforeach()
endif()

dyninst_add_test_executable(
  jump_table_rejoined_branch
  SOURCE_FILES jumpTargets.cpp
  DEPS parseAPI
)

# Both outcomes of a branch rejoin before the jump; the index is bounded by both together.
dyninst_add_test(
  parseAPI_JumpTableRejoinedBranch_rejoined_branch
  TYPE regression
  COMMAND
    jump_table_rejoined_branch $<TARGET_FILE:jump_table_rejoined_branch_rejoined_branch> f
    8
  REQUIRES host:x86_64
)

# Only the not-taken outcome of the range check reaches the jump; its bound holds and the
# jump does not read past its 8 entries.
dyninst_add_test(
  parseAPI_JumpTableRejoinedBranch_range_check
  TYPE regression
  COMMAND
    jump_table_rejoined_branch $<TARGET_FILE:jump_table_rejoined_branch_range_check> f 8
  REQUIRES host:x86_64
)

# The taken outcome of the range check loops back to the check, so a path along it runs
# the check again; only the not-taken outcome reaches the jump. Its bound holds and the
# jump does not read past its 8 entries.
dyninst_add_test(
  parseAPI_JumpTableRejoinedBranch_loop_back
  TYPE regression
  COMMAND
    jump_table_rejoined_branch $<TARGET_FILE:jump_table_rejoined_branch_loop_back> f 8
  REQUIRES host:x86_64
)
