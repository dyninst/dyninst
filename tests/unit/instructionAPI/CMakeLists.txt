include_guard(GLOBAL)

dyninst_add_test(
  instructionAPI_syscall_x86
  TYPE unit
  SOURCE_FILES syscall-x86.cpp
  DEPS instructionAPI
)

dyninst_add_test(
  instructionAPI_reused_instruction_x86
  TYPE unit
  SOURCE_FILES reused-instruction-x86.cpp
  DEPS instructionAPI
)

dyninst_add_test(
  instructionAPI_unknown_instruction_callback
  TYPE unit
  SOURCE_FILES unknown-instruction-callback.cpp
  DEPS instructionAPI
)

add_subdirectory(AST)
