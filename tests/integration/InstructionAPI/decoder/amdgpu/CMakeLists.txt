include_guard(GLOBAL)

dyninst_add_test(
  instructionAPI_amdgpu_rmw_tests
  TYPE integration
  SOURCE_FILES rmw.cpp
  DEPS instructionAPI register_tests opcode_tests
)

dyninst_add_test(
  instructionAPI_amdgpu_placeholder_tests
  TYPE integration
  SOURCE_FILES placeholder.cpp
  DEPS instructionAPI register_tests opcode_tests
)

dyninst_add_test(
  instructionAPI_amdgpu_setpc_tests
  TYPE integration
  SOURCE_FILES setpc.cpp
  DEPS instructionAPI
)
