include_guard(GLOBAL)

# A jump that finalization marks a tail call after the walk of its function
# has passed through the callee: the callee's returns must not go to the
# callers of the jumping function. Only the jumping function's own finalize
# makes the correction, so the result does not depend on the order in which
# functions are finalized. The library is x86-64 assembly, parsed, never run.
if(DYNINST_HOST_ARCH_X86_64)
  dyninst_add_library(tail_call_correction SHARED tail_call_correction.S)
  set_target_properties(tail_call_correction PROPERTIES LINKER_LANGUAGE C)
  target_link_options(tail_call_correction PRIVATE -nostdlib)
endif()

dyninst_add_test(
  parseAPI_TailCallCorrection
  TYPE regression
  SOURCE_FILES tail_call_correction.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:tail_call_correction>
  REQUIRES host:x86_64
)
