# Targets:
# - embr_os_none (`embr::os_none`): embr::os on a chip without an OS. Waiting calls return
#   EMBR_OS_CONTEXT; the rest works between interrupts and the program. Firmware only.

add_library(embr_os_none STATIC
  ../common/event.c
  ../common/pool.c
  ../common/queue.c
  ../common/semaphore.c
  ../common/status.c
  ../common/stream.c
  ../common/wait_list.c
  none.c
)
add_library(embr::os_none ALIAS embr_os_none)

target_link_libraries(embr_os_none PUBLIC embr::os)
target_compile_features(embr_os_none PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_os_none)
