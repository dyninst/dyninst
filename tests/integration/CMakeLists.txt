include_guard(GLOBAL)

message(STATUS "Enabling integration tests")

add_subdirectory(InstructionAPI/decoder/aarch64)
add_subdirectory(InstructionAPI/decoder/amdgpu)
add_subdirectory(InstructionAPI/decoder/ppc64le)
add_subdirectory(InstructionAPI/decoder/x86)
add_subdirectory(InstructionAPI/decoder/riscv)
add_subdirectory(parseAPI/NonRecursiveParse)
