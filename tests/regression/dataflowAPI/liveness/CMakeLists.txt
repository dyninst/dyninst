include_guard(GLOBAL)

dyninst_add_test(
  liveness_amdgpu_m0_scc
  TYPE regression
  SOURCE_FILES amdgpu_m0_scc.cpp
  DEPS parseAPI
  ARGS
    "${DYNINST_TEST_BINARIES_DIR}/parseAPI/IndirectControlFlowAnalysis/parseAPI_IndirectControlFlowAnalysis_908.gpubin"
  REQUIRES test_binaries
)

# The programs are assembly for the host; the tests only parse them.
dyninst_add_test_executable(
  liveness_x86_64_insns
  SOURCE_FILES x86_64_insns.c
  REQUIRES host:x86_64
)

dyninst_add_test(
  liveness_x86_64
  TYPE regression
  SOURCE_FILES liveness.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:liveness_x86_64_insns>
  REQUIRES host:x86_64
)

# Linked without a C library, so no 32-bit one is needed.
dyninst_add_test_executable(
  liveness_i386_insns
  SOURCE_FILES i386_insns.c
  COMPILE_OPTIONS -m32
  REQUIRES host:x86_64
)
if(TARGET liveness_i386_insns)
  target_link_options(liveness_i386_insns PRIVATE -m32 -nostdlib -static)
endif()

dyninst_add_test(
  liveness_i386
  TYPE regression
  SOURCE_FILES liveness.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:liveness_i386_insns>
  REQUIRES host:x86_64
)

dyninst_add_test_executable(
  liveness_aarch64_insns
  SOURCE_FILES aarch64_insns.c
  REQUIRES host:aarch64
)

dyninst_add_test(
  liveness_aarch64
  TYPE regression
  SOURCE_FILES liveness.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:liveness_aarch64_insns>
  REQUIRES host:aarch64
)

dyninst_add_test_executable(
  liveness_ppc64_insns
  SOURCE_FILES ppc64_insns.c
  REQUIRES host:ppc64le
)

dyninst_add_test(
  liveness_ppc64
  TYPE regression
  SOURCE_FILES liveness.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:liveness_ppc64_insns>
  REQUIRES host:ppc64le
)
