include_guard(GLOBAL)

# A jump table with one slot inside its function and one at another function's entry,
# assembled for the test. The library is parsed, never run.
dyninst_test_skip_reason(_no_jump_table_tail_call_fixture REQUIRES host:x86_64)
if(NOT _no_jump_table_tail_call_fixture)
  dyninst_add_library(jump_table_tail_call_fixture SHARED fixture.S)
  set_target_properties(jump_table_tail_call_fixture PROPERTIES LINKER_LANGUAGE C)
  target_link_options(jump_table_tail_call_fixture PRIVATE -nostdlib)
endif()

dyninst_add_test(
  parseAPI_jump_table_tail_call
  TYPE regression
  SOURCE_FILES jump_table_tail_call.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:jump_table_tail_call_fixture>
  REQUIRES host:x86_64
)
