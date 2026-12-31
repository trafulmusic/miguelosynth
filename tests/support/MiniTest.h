// Miguelo Synth, copyright (C) 2026 Traful. Free software under the GNU AGPL, version 3, with the terms in COPYRIGHT.txt
// Tiny test framework: TEST_CASE ("name") { CHECK (...); CHECK_LT (a, b); INFO ("%f", x); }
// Zero dependencies so the DSP tests build in seconds on every CI runner.
#pragma once

#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace minitest
{
struct Case { const char* name; void (*fn)(); };
inline std::vector<Case>& cases() { static std::vector<Case> c; return c; }
inline int& failures() { static int f = 0; return f; }
inline int& checks() { static int c = 0; return c; }

struct Registrar { Registrar (const char* n, void (*f)()) { cases().push_back ({ n, f }); } };

inline void report (bool ok, const char* file, int line, const char* fmt, ...)
{
    ++checks();
    if (ok) return;
    ++failures();
    std::printf ("    FAILED %s:%d  ", file, line);
    va_list a;
    va_start (a, fmt);
    std::vprintf (fmt, a);
    va_end (a);
    std::printf ("\n");
}

/** Runs every test whose name contains filter (all when empty). Returns the process exit code. */
inline int run (const std::string& filter)
{
    int ran = 0, failedCases = 0;
    for (const auto& c : cases())
    {
        if (! filter.empty() && std::string (c.name).find (filter) == std::string::npos) continue;
        ++ran;
        const int before = failures();
        std::printf ("[ RUN ] %s\n", c.name);
        std::fflush (stdout);
        c.fn();
        const bool ok = failures() == before;
        if (! ok) ++failedCases;
        std::printf ("[ %s ] %s\n", ok ? " OK" : "BAD", c.name);
    }
    std::printf ("\n%d tests, %d checks, %d failed checks in %d tests\n", ran, checks(), failures(), failedCases);
    return failures() == 0 && ran > 0 ? 0 : 1;
}
}

#define MT_CAT2(a, b) a##b
#define MT_CAT(a, b) MT_CAT2 (a, b)
#define TEST_CASE(name)                                                                   \
    static void MT_CAT (mt_fn_, __LINE__)();                                              \
    static const minitest::Registrar MT_CAT (mt_reg_, __LINE__) (name, MT_CAT (mt_fn_, __LINE__)); \
    static void MT_CAT (mt_fn_, __LINE__)()

#define CHECK(cond)       minitest::report ((cond), __FILE__, __LINE__, "%s", #cond)
/** Leaves the test when the rest of it makes no sense. */
#define REQUIRE(cond)     do { const bool mt_ok = (cond); minitest::report (mt_ok, __FILE__, __LINE__, "%s", #cond); if (! mt_ok) return; } while (0)
#define CHECK_LT(a, b)    do { const double mt_a = (double) (a), mt_b = (double) (b); minitest::report (mt_a <  mt_b, __FILE__, __LINE__, "%s < %s  (%g vs %g)", #a, #b, mt_a, mt_b); } while (0)
#define CHECK_GT(a, b)    do { const double mt_a = (double) (a), mt_b = (double) (b); minitest::report (mt_a >  mt_b, __FILE__, __LINE__, "%s > %s  (%g vs %g)", #a, #b, mt_a, mt_b); } while (0)
#define CHECK_NEAR(a, b, tol) do { const double mt_a = (double) (a), mt_b = (double) (b), mt_t = (double) (tol); minitest::report (std::abs (mt_a - mt_b) <= mt_t, __FILE__, __LINE__, "%s ~= %s  (%g vs %g, tol %g)", #a, #b, mt_a, mt_b, mt_t); } while (0)
#define INFO(...)         do { std::printf ("    "); std::printf (__VA_ARGS__); std::printf ("\n"); } while (0)
