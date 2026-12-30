#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace geom
{
    struct ComputeMeshSummary
    {
        std::size_t nCartesianCells = 0;
        std::size_t nCartesianDeadCells = 0;
        std::size_t nComputeCells = 0;
        std::size_t nComputeActiveCells = 0;
        std::size_t nComputeGeometryCells = 0;
        std::size_t nComputeCellsWithGeoms = 0;
        std::size_t nComputeGeoms = 0;
        std::size_t nReferencedGeoms = 0;
        std::size_t nGeometryReferences = 0;
        std::size_t cellStorageBytes = 0;
        std::size_t geomStorageBytes = 0;
        std::size_t connectivityStorageBytes = 0;
        bool complete = false;
    };

    struct ComputeMeshCheck
    {
        std::string name;
        std::size_t failures = 0;
        std::string firstError;
    };

    struct ComputeMeshValidationReport
    {
        ComputeMeshSummary summary;
        std::vector<ComputeMeshCheck> checks;

        bool passed() const noexcept
        {
            if (!summary.complete)
                return false;
            for (const auto& check : checks)
                if (check.failures != 0)
                    return false;
            return true;
        }
    };
}
