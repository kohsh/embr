if(EMBR_OS_BACKEND STREQUAL "none")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
set(EMBR_EXAMPLE_LIBRARIES embr::os_backend)
set(EMBR_EXAMPLE_SOURCES
  ../../src/os/contract/later_cases.c
  ../../src/os/contract/mutex_cases.c
  ../../src/os/contract/object_cases.c
  ../../src/os/contract/task_cases.c
  ../../src/os/contract/time_cases.c
)
