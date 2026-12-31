#pragma once

// Normalized Hunspell C++ header inclusion across Arch Linux, MSYS2, and MSVC/vcpkg.
#if defined(__has_include)
#if __has_include(<hunspell/hunspell.hxx>)
#include <hunspell/hunspell.hxx>
#else
#include <hunspell.hxx>
#endif
#else
#include <hunspell/hunspell.hxx>
#endif
