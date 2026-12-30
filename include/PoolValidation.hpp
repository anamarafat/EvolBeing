#pragma once

#include <string>
#include <vector>

namespace geom
{
    struct PoolTestResult
    {
        std::string name;
        bool passed;
        std::string error;
    };

    // Run independent unit tests using temporary pools, not the generated mesh.
    std::vector<PoolTestResult> runPoolUnitTests();
}
