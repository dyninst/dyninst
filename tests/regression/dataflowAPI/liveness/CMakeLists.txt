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

# The program is x86_64 assembly; the test only parses it.
dyninst_add_test_executable(
  liveness_x86_64_insns
  SOURCE_FILES x86_64_insns.c
  REQUIRES host:x86_64
)

dyninst_add_test(
  liveness_x86_64
  TYPE regression
  SOURCE_FILES x86_64.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:liveness_x86_64_insns>
  REQUIRES host:x86_64
)
