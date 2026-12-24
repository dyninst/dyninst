include_guard(GLOBAL)

dyninst_add_test(
  instructionAPI_amdgpu_rmw_tests
  TYPE integration
  SOURCE_FILES rmw.cpp
  DEPS instructionAPI register_tests opcode_tests
)
