# Reusable fuzzing helper for Embr and FetchContent consumers.
#
# embr_add_fuzzer(<name>
#   SOURCES <src>...
#   LIBS <target>...
#   CORPUS <dir>
#   [DICT <file>])
#
# - When EMBR_BUILD_FUZZERS is ON (host-fuzz preset, Clang): builds the
#   libFuzzer target `<name>` into `${CMAKE_BINARY_DIR}/fuzz/<name>` with
#   address + fatal undefined sanitizers. Libraries under test must be built
#   with `-fsanitize=fuzzer-no-link` (provided by the `host-fuzz` preset).
# - When EMBR_BUILD_FUZZERS is OFF (all normal host presets, including GCC
#   and MSVC): builds `<name>_replay` with FuzzReplayMain.cpp and registers
#   a CTest test `FuzzCorpus.<name>` labelled `fuzz-corpus` that replays every
#   seed in `CORPUS`.

include_guard(GLOBAL)

set_property(GLOBAL PROPERTY _EMBR_FUZZ_DIR_PROP "${CMAKE_CURRENT_LIST_DIR}/fuzz")
if(APPLE AND EMBR_BUILD_FUZZERS)
  get_filename_component(_embr_fuzz_cxx_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
  find_program(_EMBR_LLVM_SYMBOLIZER_FOUND llvm-symbolizer
    HINTS "${_embr_fuzz_cxx_dir}" "/opt/homebrew/opt/llvm/bin" "/usr/local/opt/llvm/bin"
  )
  if(_EMBR_LLVM_SYMBOLIZER_FOUND)
    set_property(GLOBAL PROPERTY _EMBR_LLVM_SYMBOLIZER_PROP "${_EMBR_LLVM_SYMBOLIZER_FOUND}")
  endif()
endif()

function(embr_add_fuzzer name)
  cmake_parse_arguments(PARSE_ARGV 1 _arg "" "CORPUS;DICT" "SOURCES;LIBS")
  if(NOT _arg_SOURCES)
    message(FATAL_ERROR "embr_add_fuzzer(${name}): SOURCES is required")
  endif()
  if(NOT _arg_CORPUS)
    message(FATAL_ERROR "embr_add_fuzzer(${name}): CORPUS is required")
  endif()

  get_property(_embr_fuzz_dir GLOBAL PROPERTY _EMBR_FUZZ_DIR_PROP)
  get_property(_embr_llvm_symbolizer GLOBAL PROPERTY _EMBR_LLVM_SYMBOLIZER_PROP)

  get_filename_component(_corpus_abs "${_arg_CORPUS}" ABSOLUTE
    BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
  )

  if(EMBR_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
      message(FATAL_ERROR
        "embr_add_fuzzer(${name}): EMBR_BUILD_FUZZERS requires Clang (use the host-fuzz preset)."
      )
    endif()
    set(_fuzz_sources ${_arg_SOURCES})
    if(APPLE AND _embr_llvm_symbolizer)
      list(APPEND _fuzz_sources "${_embr_fuzz_dir}/FuzzAsanOptions.cpp")
    endif()
    add_executable(${name} ${_fuzz_sources})
    target_include_directories(${name} PRIVATE "${_embr_fuzz_dir}/include")
    target_link_libraries(${name} PRIVATE ${_arg_LIBS})
    target_compile_features(${name} PRIVATE cxx_std_20)
    if(COMMAND embr_enable_strict_cxx_warnings)
      embr_enable_strict_cxx_warnings(${name} BASIC)
    endif()
    if(APPLE AND _embr_llvm_symbolizer)
      target_compile_definitions(${name} PRIVATE
        EMBR_FUZZ_SYMBOLIZER_PATH="${_embr_llvm_symbolizer}"
      )
    endif()
    target_compile_options(${name} PRIVATE
      -fsanitize=fuzzer,address,undefined
      -fno-sanitize-recover=undefined
    )
    target_link_options(${name} PRIVATE
      -fsanitize=fuzzer,address,undefined
      -fno-sanitize-recover=undefined
    )
    set_target_properties(${name} PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/fuzz"
      EMBR_FUZZ_CORPUS "${_corpus_abs}"
    )
    if(_arg_DICT)
      get_filename_component(_dict_abs "${_arg_DICT}" ABSOLUTE
        BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}"
      )
      set_target_properties(${name} PROPERTIES EMBR_FUZZ_DICT "${_dict_abs}")
    endif()
  elseif(EMBR_TARGET STREQUAL "host")
    set(_replay "${name}_replay")
    add_executable(${_replay}
      ${_arg_SOURCES}
      "${_embr_fuzz_dir}/FuzzReplayMain.cpp"
    )
    target_include_directories(${_replay} PRIVATE "${_embr_fuzz_dir}/include")
    target_link_libraries(${_replay} PRIVATE ${_arg_LIBS})
    target_compile_features(${_replay} PRIVATE cxx_std_20)
    if(COMMAND embr_enable_strict_cxx_warnings)
      embr_enable_strict_cxx_warnings(${_replay} BASIC)
    endif()

    add_test(
      NAME "FuzzCorpus.${name}"
      COMMAND ${_replay} "${_corpus_abs}"
    )
    set_tests_properties("FuzzCorpus.${name}" PROPERTIES
      LABELS "fuzz-corpus"
      TIMEOUT 120
    )
  endif()
endfunction()
