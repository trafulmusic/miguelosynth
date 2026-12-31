// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Usage: miguelo_tests [substring of the test names to run]
#include "support/MiniTest.h"
#include "engine/Simd.h"

int main (int argc, char** argv)
{
    const miguelo::ScopedFlushDenormals noDenormals; // the plugin always runs like this
    return minitest::run (argc > 1 ? argv[1] : "");
}
