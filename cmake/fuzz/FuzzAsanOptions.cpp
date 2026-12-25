/**
 * @file FuzzAsanOptions.cpp
 * @brief Points ASan at Homebrew's llvm-symbolizer on macOS so libFuzzer
 *        never stalls invoking `/usr/bin/atos`.
 */

#ifdef EMBR_FUZZ_SYMBOLIZER_PATH
// NOLINTBEGIN(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp)
extern "C" const char *__asan_default_options();

extern "C" const char *
__asan_default_options()
{
    return "external_symbolizer_path=" EMBR_FUZZ_SYMBOLIZER_PATH;
}
// NOLINTEND(bugprone-reserved-identifier,cert-dcl37-c,cert-dcl51-cpp)
#endif
