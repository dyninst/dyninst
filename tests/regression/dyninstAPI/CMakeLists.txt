include_guard(GLOBAL)

add_subdirectory(aarch64_tramp_spr)
add_subdirectory(ZydisUnknownInsn)
add_subdirectory(ASTs/operandAST)
add_subdirectory(parsing/sharedLoopBlock)
add_subdirectory(parsing/splitLoopBlock)
add_subdirectory(preamble_pc)
add_subdirectory(Relocation/Transformers/Instrumenter)
