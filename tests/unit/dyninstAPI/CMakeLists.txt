include_guard(GLOBAL)

add_subdirectory(emitter)

dyninst_add_test(
  dyninstAPI_bpatch_field
  TYPE unit
  SOURCE_FILES bpatch_field.cpp
  DEPS dyninstAPI
)
