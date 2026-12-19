# embr_find_stm32()
#   For EMBR_HAL_BACKEND=stm32f4 or stm32g4 firmware builds: fetches ST's CMSIS
#   and HAL through stm32-cmake and finds them for EMBR_STM32_CHIP (e.g.
#   STM32F411CE or STM32G474CE), making the imported targets
#   (CMSIS::STM32::<device>, HAL::STM32::F4::* / HAL::STM32::G4::*) global so
#   every module and the consumer's executables can link them.
#   Called once by Embr's CMakeLists.txt (or consumer board integration).

include_guard(GLOBAL)

macro(embr_find_stm32)
  if(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    set(_embr_stm32_family "G4")
  elseif(EMBR_HAL_BACKEND STREQUAL "stm32f4")
    set(_embr_stm32_family "F4")
  else()
    message(FATAL_ERROR "embr_find_stm32() requires EMBR_HAL_BACKEND=stm32f4 or stm32g4 (got '${EMBR_HAL_BACKEND}').")
  endif()

  if(NOT TARGET CMSIS::STM32::${_embr_stm32_family})
    if(POLICY CMP0218)
      cmake_policy(PUSH)
      cmake_policy(SET CMP0218 NEW)
      cmake_diagnostic(PUSH)
      cmake_diagnostic(SET CMD_DEPRECATED IGNORE)
      if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
        cmake_diagnostic(SET CMD_STRICT IGNORE RECURSE)
      endif()
    else()
      set(_embr_prev_warn_deprecated "${CMAKE_WARN_DEPRECATED}")
      set(CMAKE_WARN_DEPRECATED OFF)
    endif()

    stm32_fetch_cmsis(${_embr_stm32_family})
    stm32_fetch_hal(${_embr_stm32_family})
    find_package(CMSIS COMPONENTS ${EMBR_STM32_CHIP} REQUIRED)
    find_package(HAL COMPONENTS STM32${_embr_stm32_family} REQUIRED)

    if(POLICY CMP0218)
      cmake_diagnostic(POP)
      cmake_policy(POP)
    else()
      set(CMAKE_WARN_DEPRECATED "${_embr_prev_warn_deprecated}")
      unset(_embr_prev_warn_deprecated)
    endif()

    get_directory_property(_embr_stm32_imported IMPORTED_TARGETS)
    set_target_properties(${_embr_stm32_imported} PROPERTIES IMPORTED_GLOBAL TRUE)
  endif()
  unset(_embr_stm32_family)
endmacro()
