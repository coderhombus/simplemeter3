#pragma once

// The host test binary replaces global operator new (HostTests.cpp) and counts allocations
// made on threads that set countAllocations.

#include <atomic>

namespace asx::test
{
extern thread_local bool countAllocations;
extern std::atomic<long> allocationCount;

/** Counts allocations on this thread for its lifetime. */
struct ScopedAllocationCount
{
    long start;
    ScopedAllocationCount() : start (allocationCount.load()) { countAllocations = true; }
    ~ScopedAllocationCount() { countAllocations = false; }
    long count() const { return allocationCount.load() - start; }
};
/** Stops counting on this thread for its lifetime (for work that is not under test). */
struct ScopedAllocationPause
{
    bool previous;
    ScopedAllocationPause() : previous (countAllocations) { countAllocations = false; }
    ~ScopedAllocationPause() { countAllocations = previous; }
};
} // namespace asx::test
