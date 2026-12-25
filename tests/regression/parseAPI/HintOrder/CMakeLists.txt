include_guard(GLOBAL)

# The parseAPI library itself has thousands of function symbols.
dyninst_add_test(
  parseAPI_hint_order
  TYPE regression
  SOURCE_FILES hint_order.cpp
  DEPS parseAPI
  ARGS $<TARGET_FILE:parseAPI>
)
