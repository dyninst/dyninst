include_guard(GLOBAL)

# A jump-table index read after a call: the bound must forget the registers the
# callee may write and keep the ones it must preserve. The libraries are x86-64
# assembly, parsed, never run.
if(DYNINST_HOST_ARCH_X86_64)
  foreach(_fixture call_return callee_saved syscall_rax)
    add_library(jump_table_call_return_${_fixture} SHARED ${_fixture}.S)
    set_target_properties(jump_table_call_return_${_fixture} PROPERTIES LINKER_LANGUAGE C)
    target_link_options(jump_table_call_return_${_fixture} PRIVATE -nostdlib)
  endforeach()
endif()

dyninst_add_test_executable(
  jump_table_call_return
  SOURCE_FILES jumpTargets.cpp
  DEPS parseAPI
)

# The index is the callee's return value; the constant the register held before
# the call must not bound it.
dyninst_add_test(
  parseAPI_JumpTableCallReturn_call_return
  TYPE regression
  COMMAND jump_table_call_return $<TARGET_FILE:jump_table_call_return_call_return> f 4
  REQUIRES host:x86_64
)

# The index is in a callee-saved register; its bound from before the call holds.
dyninst_add_test(
  parseAPI_JumpTableCallReturn_callee_saved
  TYPE regression
  COMMAND jump_table_call_return $<TARGET_FILE:jump_table_call_return_callee_saved> f 4
  REQUIRES host:x86_64
)

# A system call ends its block like a call; the index is its return value.
dyninst_add_test(
  parseAPI_JumpTableCallReturn_syscall_rax
  TYPE regression
  COMMAND jump_table_call_return $<TARGET_FILE:jump_table_call_return_syscall_rax> f 4
  REQUIRES host:x86_64
)
