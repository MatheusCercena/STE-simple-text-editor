#pragma once

// Normalized SQLCipher header inclusion across Arch Linux, MSYS2, and MSVC/vcpkg.
#if defined(__has_include)
#if __has_include(<sqlcipher/sqlite3.h>)
#include <sqlcipher/sqlite3.h>
#else
#include <sqlite3.h>
#endif
#else
#include <sqlcipher/sqlite3.h>
#endif
