#include "PoolValidation.hpp"

#include <iostream>

int main()
{
    bool passed = true;
    for (const auto& result : geom::runPoolUnitTests())
    {
        std::cout << (result.passed ? "[PASS] " : "[FAIL] ") << result.name;
        if (!result.passed)
        {
            std::cout << ": " << result.error;
            passed = false;
        }
        std::cout << '\n';
    }
    return passed ? 0 : 1;
}
