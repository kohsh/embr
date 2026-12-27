embr_hal_peripheral(adc
  SOURCES ../irq/adc_engine.c ../irq/async_op.c adc.c
  LIBRARIES hardware_adc hardware_dma
)
