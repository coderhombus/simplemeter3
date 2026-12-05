#pragma once

// Minimal dependency-free test harness: TEST_CASE registers a function, CHECK/CHECK_NEAR
// record failures without stopping the test, REQUIRE stops it. Run the binary; exit code
// is the number of failed test cases.

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace asx::test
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
} // namespace asx::test

#define ASX_TEST_CONCAT2(a, b) a##b
#define ASX_TEST_CONCAT(a, b) ASX_TEST_CONCAT2 (a, b)

#define TEST_CASE(name)                                                                              \
    static void ASX_TEST_CONCAT (asx_test_fn_, __LINE__)();                                               \
    static const asx::test::Registrar ASX_TEST_CONCAT (asx_test_reg_, __LINE__) { name, &ASX_TEST_CONCAT (asx_test_fn_, __LINE__) }; \
    static void ASX_TEST_CONCAT (asx_test_fn_, __LINE__)()

#define CHECK(cond)                                                                                  \
    do { if (! (cond)) asx::test::fail (__FILE__, __LINE__, "CHECK(" #cond ")"); } while (false)

#define REQUIRE(cond)                                                                                \
    do { if (! (cond)) { asx::test::fail (__FILE__, __LINE__, "REQUIRE(" #cond ")"); throw asx::test::RequireFailed {}; } } while (false)

#define CHECK_NEAR(actual, expected, tolerance)                                                      \
    do {                                                                                             \
        const double asx_a = static_cast<double> (actual), asx_e = static_cast<double> (expected);  \
        if (! (std::abs (asx_a - asx_e) <= static_cast<double> (tolerance)))                         \
            asx::test::fail (__FILE__, __LINE__, std::string ("CHECK_NEAR(" #actual ", " #expected "): ") \
                                                   + std::to_string (asx_a) + " vs " + std::to_string (asx_e)); \
    } while (false)
