embr_hal_peripheral(rng
  SOURCES ../rng/rng_fill.c ../rng/rng_source.c adc_claim.c rng.c
  LIBRARIES idf::bootloader_support
)
