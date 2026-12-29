include_guard(GLOBAL)

# Unwind tables are asked for explicitly, as not every target emits them by
# default for C code. The library is stripped so that no symbol names the
# function the test looks for.
dyninst_add_library(eh_frame_hints_fde_only SHARED fde_only.c)
target_compile_options(eh_frame_hints_fde_only PRIVATE -fasynchronous-unwind-tables)
target_link_options(eh_frame_hints_fde_only PRIVATE -Wl,--strip-all)

dyninst_add_test(
  parseAPI_eh_frame_hints
  TYPE regression
  SOURCE_FILES eh_frame_hints.cpp
  DEPS parseAPI ${CMAKE_DL_LIBS}
  ARGS $<TARGET_FILE:eh_frame_hints_fde_only>
)
