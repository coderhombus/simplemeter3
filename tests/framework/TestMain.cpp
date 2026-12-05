#include "framework/TestHarness.h"

#include <cstring>

int main (int argc, char** argv)
{
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int failedCases = 0, run = 0;

    for (const auto& test : asx::test::registry())
    {
        if (filter != nullptr && std::strstr (test.name, filter) == nullptr)
            continue;

        ++run;
        asx::test::currentFailures() = 0;
        try
        {
            test.fn();
        }
        catch (const asx::test::RequireFailed&)
        {
        }
        catch (...)
        {
            asx::test::fail (__FILE__, __LINE__, "unexpected exception");
        }

        const bool ok = asx::test::currentFailures() == 0;
        std::printf ("[%s] %s\n", ok ? " OK " : "FAIL", test.name);
        failedCases += ok ? 0 : 1;
    }

    std::printf ("\n%d test case(s), %d failed\n", run, failedCases);
    return failedCases;
}
