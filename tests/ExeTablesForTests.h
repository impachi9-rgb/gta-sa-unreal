// The tables of gta_sa.exe the core reads at start (ExeTables.h) for a test whose systems use them.
// CTest passes SA_GAME_EXE (cmake/ExeTables.cmake); the test lists itself there.
#pragma once

#include "ExeTables.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace sa_test {

// True when the tables are loaded. With SA_GAME_EXE empty it prints the SKIP line CTest reports
// and returns false: the caller returns 0. A path that does not load ends the test as a failure.
inline bool LoadExeTablesOrSkip() {
    if (sa::ExeTablesLoaded()) {
        return true;
    }
    const char* path = std::getenv("SA_GAME_EXE");
    if (!path || !*path) {
        std::printf("SKIP: SA_GAME_EXE is empty; this test needs the tables of the player's gta_sa.exe\n");
        return false;
    }
    std::string error;
    if (!sa::LoadExeTables(path, error)) {
        std::fprintf(stderr, "SA_GAME_EXE: %s\n", error.c_str());
        std::exit(1);
    }
    return true;
}

}
