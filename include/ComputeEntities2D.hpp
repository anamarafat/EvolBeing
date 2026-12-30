#pragma once

#include "EntityFlags.hpp"
#include "MemoryPool.hpp"
#include "ConnectivityPool.hpp"

namespace geom
{

    struct ComputeGeom2D
    {
        // Edge endpoints
        double x0 = 0.0;
        double y0 = 0.0;
        double x1 = 0.0;
        double y1 = 0.0;

        // Unit normal
        double nx = 0.0;
        double ny = 0.0;

        // Boundary classification
        flagType boundaryFlags = 0;
    };

    struct ComputeCell2D
    {
        // Original Cartesian cell index
        PoolIndex cartesianID = INVALID_POOL_INDEX;

        // Cell classification
        flagType flag = FLAG_DEAD;

        // Cell-to-geometry connectivity
        ConnectivityList geometry;
    };

} // namespace geom