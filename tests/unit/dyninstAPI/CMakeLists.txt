include_guard(GLOBAL)

add_subdirectory(emitter)

dyninst_add_test(
  dyninstAPI_bpatch_cblock
  TYPE unit
  SOURCE_FILES bpatch_cblock.cpp
  DEPS dyninstAPI
)
