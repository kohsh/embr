# Targets:
# - embr_os_tests (executable): what the OS backends share and doesn't need a kernel.

add_executable(embr_os_tests
  ContractTest.cpp
  CppTest.cpp
  TicksTest.cpp
  TimeTest.cpp
  ../contract/later_cases.c
  ../contract/mutex_cases.c
  ../contract/object_cases.c
  ../contract/task_cases.c
  ../contract/time_cases.c
)
target_include_directories(embr_os_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/os)
target_link_libraries(embr_os_tests PRIVATE embr::os_host GTest::gtest_main)
target_compile_features(embr_os_tests PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_os_tests)
gtest_discover_tests(embr_os_tests PROPERTIES LABELS "os")

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(
    NAME Guides.Python
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_guides.py
  )
  set_tests_properties(Guides.Python PROPERTIES LABELS "os" TIMEOUT 180)
endif()
