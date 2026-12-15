include_guard(GLOBAL)

# ppc64le only for now: on x86_64 the rewritten program crashes when the runtime
# library is built with clang 20, whose R_X86_64_REX_GOTPCRELX relocations the
# static linker resolves like R_X86_64_PC32 (emitElfStatic-x86.C).

include(DyninstCheckStaticExeSupported)
dyninst_check_static_exe_supported(LANGUAGES C CXX)

# The program the test rewrites, linked statically.
dyninst_add_test_executable(
  static_added_call_mutatee
  SOURCE_FILES mutatee.c
  REQUIRES static_exe static_link_objects host:ppc64le native
)
if(TARGET static_added_call_mutatee)
  target_link_options(static_added_call_mutatee PRIVATE ${DYNINST_C_STATIC_EXE_LINK_FLAG})
endif()

# The archive the rewriter links into it. Its function calls back into the program
# and into the program's libc.
dyninst_test_skip_reason(
  _no_static
  REQUIRES static_exe static_link_objects host:ppc64le native
)
if("${_no_static}" STREQUAL "")
  add_library(static_added_call_lib STATIC added.c)
endif()

# The test runs the rewritten program, so the generated code must be for the host.
dyninst_add_test(
  dyninstAPI_static_added_call
  TYPE regression
  SOURCE_FILES static_added_call.cpp
  DEPS dyninstAPI
  ARGS
    $<TARGET_FILE:static_added_call_mutatee> $<TARGET_FILE:static_added_call_lib>
    ${CMAKE_CURRENT_BINARY_DIR}/rewritten
  REQUIRES static_exe static_link_objects host:ppc64le native
  PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
if(TARGET dyninstAPI_static_added_call)
  add_dependencies(dyninstAPI_static_added_call dyninstAPI_RT dyninstAPI_RT_static)
endif()
