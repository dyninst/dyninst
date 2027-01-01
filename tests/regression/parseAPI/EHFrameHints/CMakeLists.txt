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

# Object files, for the host and, on x86_64, for i386, from which no range
# may come: their .eh_frame initial locations wait for relocations. Of these
# targets only i386 (REL relocations) leaves a non-zero value there.
dyninst_add_test_executable(
  eh_frame_object
  SOURCE_FILES eh_frame_object.cpp
  DEPS symtabAPI
)

dyninst_add_library(eh_frame_hints_object OBJECT two_functions.c)
target_compile_options(eh_frame_hints_object PRIVATE -fasynchronous-unwind-tables)

dyninst_add_test(
  parseAPI_eh_frame_hints_object
  TYPE regression
  COMMAND $<TARGET_FILE:eh_frame_object> $<TARGET_OBJECTS:eh_frame_hints_object>
)

# Compiled only, so no 32-bit C library is needed.
dyninst_test_skip_reason(_no_i386_object REQUIRES host:x86_64)
if("${_no_i386_object}" STREQUAL "")
  dyninst_add_library(eh_frame_hints_object_i386 OBJECT two_functions.c)
  target_compile_options(
    eh_frame_hints_object_i386
    PRIVATE -m32 -fasynchronous-unwind-tables
  )
endif()

dyninst_add_test(
  parseAPI_eh_frame_hints_object_i386
  TYPE regression
  COMMAND $<TARGET_FILE:eh_frame_object> $<TARGET_OBJECTS:eh_frame_hints_object_i386>
  REQUIRES host:x86_64
)

# Hand-written CFI for x86_64 and i386: a part split off from a function, which
# starts with a one-byte nop, and a function that starts with a one-byte push.
dyninst_add_test_executable(
  eh_frame_cold
  SOURCE_FILES eh_frame_cold.cpp
  DEPS symtabAPI
  REQUIRES host:x86_64
)

dyninst_test_skip_reason(_no_cold_part REQUIRES host:x86_64)
foreach(arch IN ITEMS x86_64 i386)
  if("${_no_cold_part}" STREQUAL "")
    dyninst_add_library(eh_frame_hints_cold_${arch} SHARED cold_part.S)
    set_target_properties(eh_frame_hints_cold_${arch} PROPERTIES LINKER_LANGUAGE C)
    target_link_options(eh_frame_hints_cold_${arch} PRIVATE -nostdlib)
    if(arch STREQUAL "i386")
      target_compile_options(eh_frame_hints_cold_${arch} PRIVATE -m32)
      target_link_options(eh_frame_hints_cold_${arch} PRIVATE -m32)
    endif()
  endif()

  dyninst_add_test(
    parseAPI_eh_frame_hints_cold_${arch}
    TYPE regression
    COMMAND $<TARGET_FILE:eh_frame_cold> $<TARGET_FILE:eh_frame_hints_cold_${arch}>
    REQUIRES host:x86_64
  )
endforeach()
