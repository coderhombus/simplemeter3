#pragma once

// Minimal dependency-free test harness: TEST_CASE registers a function, CHECK/CHECK_NEAR
// record failures without stopping the test, REQUIRE stops it. Run the binary; exit code
// is the number of failed test cases.

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace sm3test
{
struct TestCase
{
    const char* name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry()
{
    static std::vector<TestCase> tests;
    return tests;
}

inline int& currentFailures()
{
    static int failures = 0;
    return failures;
}

struct Registrar
{
    Registrar (const char* name, std::function<void()> fn) { registry().push_back ({ name, std::move (fn) }); }
};

struct RequireFailed {};

inline void fail (const char* file, int line, const std::string& message)
{
    ++currentFailures();
    std::printf ("    FAIL %s:%d: %s\n", file, line, message.c_str());
}
} // namespace sm3test

#define SM3_CONCAT2(a, b) a##b
#define SM3_CONCAT(a, b) SM3_CONCAT2 (a, b)

#define TEST_CASE(name)                                                                              \
    static void SM3_CONCAT (sm3_test_fn_, __LINE__)();                                               \
    static const sm3test::Registrar SM3_CONCAT (sm3_test_reg_, __LINE__) { name, &SM3_CONCAT (sm3_test_fn_, __LINE__) }; \
    static void SM3_CONCAT (sm3_test_fn_, __LINE__)()

#define CHECK(cond)                                                                                  \
    do { if (! (cond)) sm3test::fail (__FILE__, __LINE__, "CHECK(" #cond ")"); } while (false)

#define REQUIRE(cond)                                                                                \
    do { if (! (cond)) { sm3test::fail (__FILE__, __LINE__, "REQUIRE(" #cond ")"); throw sm3test::RequireFailed {}; } } while (false)

#define CHECK_NEAR(actual, expected, tolerance)                                                      \
    do {                                                                                             \
        const double sm3_a = static_cast<double> (actual), sm3_e = static_cast<double> (expected);  \
        if (! (std::abs (sm3_a - sm3_e) <= static_cast<double> (tolerance)))                         \
            sm3test::fail (__FILE__, __LINE__, std::string ("CHECK_NEAR(" #actual ", " #expected "): ") \
                                                   + std::to_string (sm3_a) + " vs " + std::to_string (sm3_e)); \
    } while (false)
