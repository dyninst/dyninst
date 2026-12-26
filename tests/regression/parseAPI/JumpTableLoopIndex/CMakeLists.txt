include_guard(GLOBAL)

# The index of each jump table is a loop counter, or is checked by a "!=" test.
# The bound analysis must widen the counter to its exit test, and must not take
# a bound from an iteration it cut off (#2706).
dyninst_add_test_executable(
  JumpTableLoopIndex
  SOURCE_FILES jtLoopIndex.cpp
  DEPS parseAPI
  REQUIRES test_binaries
)
set(_fpath "${DYNINST_TEST_BINARIES_DIR}/parseAPI/JumpTableCases/x86_64")

# search_loop: a search over 9 records with the exit test "!= 9": index [0,8].
# search_loop_long: the same with 40 records, more than the visit limit.
# count_down: for (i = 20; i != 9; i--): index [10,20].
# step_two: steps by 2 from 0 with "!= 9": no bound, the whole table is read.
# jne_not_loop: "!= 5" and "!= 9" tests that are not loop exits.
# shr_loop: halved from 8 in a loop whose exit tests another register: [0,4].
dyninst_add_test(
  parseAPI_JumpTableLoopIndex_search_loop
  TYPE regression
  COMMAND JumpTableLoopIndex "${_fpath}/search_loop.so" search_loop=9
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableLoopIndex_search_loop_long
  TYPE regression
  COMMAND JumpTableLoopIndex "${_fpath}/search_loop_long.so" search_loop_long=40
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableLoopIndex_count_down
  TYPE regression
  COMMAND JumpTableLoopIndex "${_fpath}/count_down.so" count_down=11
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableLoopIndex_step_two
  TYPE regression
  COMMAND JumpTableLoopIndex "${_fpath}/step_two.so" step_two>=12
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableLoopIndex_jne_not_loop
  TYPE regression
  COMMAND JumpTableLoopIndex "${_fpath}/jne_not_loop.so" jne_mid=10 jne_top=9
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
dyninst_add_test(
  parseAPI_JumpTableLoopIndex_shr_loop
  TYPE regression
  COMMAND JumpTableLoopIndex "${_fpath}/shr_loop.so" shr_loop=5
  REQUIRES test_binaries
  PROPERTIES ENVIRONMENT "OMP_NUM_THREADS=1"
)
