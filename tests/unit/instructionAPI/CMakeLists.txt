include_guard(GLOBAL)

dyninst_add_test(
  instructionAPI_syscall_x86
  TYPE unit
  SOURCE_FILES syscall-x86.cpp
  DEPS instructionAPI
)

dyninst_add_test(
  instructionAPI_unknown_instruction_callback
  TYPE unit
  SOURCE_FILES unknown-instruction-callback.cpp
  DEPS instructionAPI
)

dyninst_add_test(
  instructionAPI_tzcnt_lzcnt_x86
  TYPE unit
  SOURCE_FILES tzcnt-lzcnt-x86.cpp
  DEPS instructionAPI
)

dyninst_add_test(
  instructionAPI_rep_string_ops_x86
  TYPE unit
  SOURCE_FILES rep-string-ops-x86.cpp
  DEPS instructionAPI
)

add_subdirectory(AST)
