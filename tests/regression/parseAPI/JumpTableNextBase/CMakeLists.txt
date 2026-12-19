include_guard(GLOBAL)

# Jump tables laid out so that reading one wrongly costs another one cases (see
# the comment at the top of each fixture). The libraries are x86-64 assembly,
# parsed, never run; the parse order the cascade needs holds in a serial parse.
if(DYNINST_HOST_ARCH_X86_64)
  foreach(
    _fixture
    cascade
    biased_base
    data_pointer
    folded_offset
    call_return
    escaped_slot
  )
    add_library(jump_table_next_base_${_fixture} SHARED ${_fixture}.S)
    set_target_properties(jump_table_next_base_${_fixture} PROPERTIES LINKER_LANGUAGE C)
    target_link_options(jump_table_next_base_${_fixture} PRIVATE -nostdlib)
  endforeach()
endif()

# A read without a bound must end at the next table, so that it costs no other
# jump its table.
dyninst_add_test(
  parseAPI_JumpTableNextBase_cascade
  TYPE regression
  SOURCE_FILES nextBase.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:jump_table_next_base_cascade> fl=4 fv=4
  REQUIRES host:x86_64
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)

# A read with a bound must not end at a lea target inside its table.
dyninst_add_test(
  parseAPI_JumpTableNextBase_biased_base
  TYPE regression
  COMMAND
    $<TARGET_FILE:parseAPI_JumpTableNextBase_cascade>
    $<TARGET_FILE:jump_table_next_base_biased_base> f1=8 f2=4
  REQUIRES host:x86_64
)
dyninst_add_test(
  parseAPI_JumpTableNextBase_data_pointer
  TYPE regression
  COMMAND
    $<TARGET_FILE:parseAPI_JumpTableNextBase_cascade>
    $<TARGET_FILE:jump_table_next_base_data_pointer> f1=8
  REQUIRES host:x86_64
)

# A read without a bound that starts below its table's base must not end at that base.
dyninst_add_test(
  parseAPI_JumpTableNextBase_folded_offset
  TYPE regression
  COMMAND
    $<TARGET_FILE:parseAPI_JumpTableNextBase_cascade>
    $<TARGET_FILE:jump_table_next_base_folded_offset> f1=4 f2=6
  REQUIRES host:x86_64
)

# A bound from the slice that reads no entry is wrong: the table is read as without a bound.
dyninst_add_test(
  parseAPI_JumpTableNextBase_call_return
  TYPE regression
  COMMAND
    $<TARGET_FILE:parseAPI_JumpTableNextBase_cascade>
    $<TARGET_FILE:jump_table_next_base_call_return> f=4
  REQUIRES host:x86_64
)
dyninst_add_test(
  parseAPI_JumpTableNextBase_escaped_slot
  TYPE regression
  COMMAND
    $<TARGET_FILE:parseAPI_JumpTableNextBase_cascade>
    $<TARGET_FILE:jump_table_next_base_escaped_slot> f=4
  REQUIRES host:x86_64
)
