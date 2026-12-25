include_guard(GLOBAL)

# Two instructions InstructionAPI cannot decode before a ret. Only a build with
# Zydis has the built-in callback that lets decoding and parsing continue past
# them, and the library is x86-64 assembly.
if(DYNINST_HOST_ARCH_X86_64)
  dyninst_add_library(zydis_unknown_insn SHARED unknown_insn.S)
  set_target_properties(zydis_unknown_insn PROPERTIES LINKER_LANGUAGE C)
  target_link_options(zydis_unknown_insn PRIVATE -nostdlib)
endif()

dyninst_add_test(
  parseAPI_ZydisUnknownInsn
  TYPE regression
  SOURCE_FILES zydisUnknownInsn.cpp
  DEPS parseAPI instructionAPI
  ARGS $<TARGET_FILE:zydis_unknown_insn>
  REQUIRES zydis host:x86_64
)
