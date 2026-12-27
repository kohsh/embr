include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_os_host (`embr::os_host`): embr::os on a computer, on the C++ standard library:
#   real threads, and a clock that a test can move. For tests and simulators.

find_package(Threads REQUIRED)

add_library(embr_os_host STATIC
  ../common/event.c
  ../common/pool.c
  ../common/queue.c
  ../common/semaphore.c
  ../common/status.c
  ../common/stream.c
  ../common/timer.c
  ../common/wait_list.c
  ../common/work.c
  wait.cpp
  HostKernel.cpp
  kernel.cpp
  mutex.cpp
  task.cpp
)
add_library(embr::os_host ALIAS embr_os_host)

target_include_directories(embr_os_host PUBLIC include)
target_link_libraries(embr_os_host PUBLIC embr::os Threads::Threads)
target_compile_features(embr_os_host PRIVATE cxx_std_20)
embr_enable_strict_cxx_warnings(embr_os_host)
