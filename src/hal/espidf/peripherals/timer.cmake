embr_hal_peripheral(timer
  SOURCES ../irq/timer_api.c ../irq/timer_queue.c clock.c
  LIBRARIES idf::esp_driver_gptimer
)
