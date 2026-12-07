include_guard(GLOBAL)

# A function with an instruction only Zydis could decode can't be instrumented.
# The library comes from tests/regression/parseAPI/ZydisUnknownInsn.
dyninst_add_test(
  dyninstAPI_ZydisUnknownInsn
  TYPE regression
  SOURCE_FILES zydisUnknownInsnInstrumentable.cpp
  DEPS dyninstAPI
  ARGS $<TARGET_FILE:zydis_unknown_insn>
  REQUIRES zydis host:x86_64
  PROPERTIES ENVIRONMENT "DYNINSTAPI_RT_LIB=$<TARGET_FILE:dyninstAPI_RT>"
)
if(TARGET dyninstAPI_ZydisUnknownInsn)
  add_dependencies(dyninstAPI_ZydisUnknownInsn dyninstAPI_RT)
endif()
