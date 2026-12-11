include_guard(GLOBAL)

dyninst_add_test(
  parseAPI_lea_nop_x86
  TYPE unit
  SOURCE_FILES lea-nop-x86.cpp
  DEPS parseAPI
)

dyninst_add_test(parseAPI_edge_kinds TYPE unit SOURCE_FILES edge-kinds.cpp DEPS parseAPI)

dyninst_add_test(
  parseAPI_thunk_reach
  TYPE unit
  SOURCE_FILES thunk-reach.cpp
  DEPS parseAPI
)

dyninst_add_test(
  parseAPI_call_edge_list
  TYPE unit
  SOURCE_FILES call-edge-list.cpp
  DEPS parseAPI
)
