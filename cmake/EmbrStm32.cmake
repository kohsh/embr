# embr_find_stm32()
#   For EMBR_HAL_BACKEND=stm32f4 firmware builds: fetches ST's CMSIS and HAL
#   through stm32-cmake and finds them for EMBR_STM32_CHIP (e.g. STM32F411CE),
#   making the imported targets (CMSIS::STM32::<device>, HAL::STM32::F4::*)
#   global so every module and the consumer's executables can link them.
#   Called once by Embr's CMakeLists.txt.

include_guard(GLOBAL)

macro(embr_find_stm32)
  if(NOT TARGET CMSIS::STM32::F4)
    stm32_fetch_cmsis(F4)
    stm32_fetch_hal(F4)
    find_package(CMSIS COMPONENTS ${EMBR_STM32_CHIP} REQUIRED)
    find_package(HAL COMPONENTS STM32F4 REQUIRED)
    get_directory_property(_embr_stm32_imported IMPORTED_TARGETS)
    set_target_properties(${_embr_stm32_imported} PROPERTIES IMPORTED_GLOBAL TRUE)
  endif()
endmacro()
