# Says when a firmware compiler is not the version that Embr expects.
#
# The same source and the same compiler version give the same firmware. A compiler
# found on the PATH or in an install folder may be another version: then the
# build works, but its bytes differ from a release's. This says so: a warning,
# or an error with EMBR_REQUIRE_TOOLCHAIN_VERSION=ON (release builds and CI's
# comparisons turn it on).

include_guard(GLOBAL)

option(
  EMBR_REQUIRE_TOOLCHAIN_VERSION
  "Stop the configure when a firmware compiler is not the version Embr expects"
  OFF
)

# Compares @p gcc's version (`-dumpfullversion`, such as 13.2.1) with
# @p expected, and warns or stops when they differ. @p name names the
# toolchain in the message, @p release the package that has @p expected, and
# @p fetch_option the option that downloads it.
function(embr_check_toolchain_version gcc expected name release fetch_option)
  execute_process(
    COMMAND "${gcc}" -dumpfullversion
    OUTPUT_VARIABLE _version
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE _rc
  )
  if(NOT _rc EQUAL 0 OR _version STREQUAL "")
    set(_version "unknown")
  endif()
  if(_version STREQUAL expected)
    return()
  endif()
  set(_text
    "${name} '${gcc}' is GCC ${_version}, not ${expected} (${release}). "
    "The firmware builds, but its bytes differ from a build with ${release}. "
    "To use ${release}, remove the other one from the PATH or pass its folder, "
    "or set ${fetch_option}=ON to download it.")
  string(CONCAT _text ${_text})
  if(EMBR_REQUIRE_TOOLCHAIN_VERSION)
    message(FATAL_ERROR "${_text}")
  else()
    message(WARNING "${_text}")
  endif()
endfunction()
