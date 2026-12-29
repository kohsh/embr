# Host-only dependencies, each fetched once. A consumer that already defines
# the target (asio_standalone, CLI11::CLI11, GTest::gtest) keeps its own.
#
# - embr_fetch_asio(): Standalone Asio as `asio_standalone` (TCP transports)
# - embr_fetch_cli11(): CLI11 (command-line tools)
# - embr_fetch_googletest(): GoogleTest and GoogleMock (unit tests)

include_guard(GLOBAL)
include(FetchContent)

function(embr_fetch_asio)
  if(TARGET asio_standalone)
    return()
  endif()
  FetchContent_Declare(
    asio
    GIT_REPOSITORY https://github.com/chriskohlhoff/asio.git
    GIT_TAG        231cb29bab30f82712fcd54faaea42424cc6e710 # asio-1-36-0
  )
  embr_make_third_party_available(asio)
  add_library(asio_standalone INTERFACE)
  target_include_directories(asio_standalone
    SYSTEM INTERFACE ${asio_SOURCE_DIR}/asio/include
  )
  target_compile_definitions(asio_standalone
    INTERFACE
      ASIO_STANDALONE
      ASIO_NO_DEPRECATED
      $<$<PLATFORM_ID:Windows>:_WIN32_WINNT=0x0A00>
  )
  if(WIN32)
    target_link_libraries(asio_standalone INTERFACE ws2_32 mswsock)
  endif()
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # Asio's std_fenced_block uses std::atomic_thread_fence, which GCC's
    # -Wtsan flags under -fsanitize=thread -Werror.
    target_compile_options(asio_standalone INTERFACE -Wno-tsan)
  endif()
endfunction()

function(embr_fetch_cli11)
  if(TARGET CLI11::CLI11)
    return()
  endif()
  set(CLI11_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(CLI11_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(CLI11_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(CLI11_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    cli11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11
    GIT_TAG        cbd58a3696887b34c70949aef21a71735a0c2ad5 # v2.7.2
  )
  embr_make_third_party_available(cli11)
endfunction()

function(embr_fetch_googletest)
  if(TARGET GTest::gtest)
    return()
  endif()
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(BUILD_GMOCK ON CACHE BOOL "" FORCE)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        52eb8108c5bdec04579160ae17225d66034bd723 # v1.17.0
  )
  embr_make_third_party_available(googletest)
endfunction()

# embr_discover_tests(<target> [PROPERTIES ...])
#   gtest_discover_tests() with time for a busy computer: the build runs each test
#   program once to list its tests, and CMake's own limit for that is 5 s. A build
#   machine that stood still for 4 s went over it.
function(embr_discover_tests target)
  include(GoogleTest)
  gtest_discover_tests(${target} DISCOVERY_TIMEOUT 60 ${ARGN})
endfunction()
