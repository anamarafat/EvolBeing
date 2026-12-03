#include "Geometry2D.hpp"
#include "ComputeMesh2D.hpp"
#include "CartesianGrid.hpp"

#include <iostream>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace geom
{

    bool ComputeMesh2D::computeMesh(const FinalizedGeometry2D&  finalizedGeometry,
                                    CartesianGrid& grid)
    {
        clear();
    
        /* find the closed loops for each region */
        if(!assignRegionLoops(finalizedGeometry))
        {
            return false;
        }

        grid.clear(); // Clear any existing mesh data in the CartesianGrid
        generateCartesianComuteMesh(finalizedGeometry, grid, targetCellSize_);



        return true;
    }

    void ComputeMesh2D::generateCartesianComuteMesh(const FinalizedGeometry2D& finalizedGeometry, 
                                                    CartesianGrid& grid, const double cellSize)
    {

    }

    // Clear any existing mesh data here
    void ComputeMesh2D::clear() noexcept
    {
        for (auto& seed : regionSeeds_)
            seed.loops.clear();
    }

    void ComputeMesh2D::setTargetCellSize(double size)
    {
        if (!std::isfinite(size) || size <= 0.0)
            throw std::invalid_argument("Target cell size must be positive and finite.");
        targetCellSize_ = size;
    }

    bool ComputeMesh2D::removeRegion(std::uint32_t id)
    {
        return std::erase_if(regionSeeds_, [id](const RegionSeed& seed) {
            return seed.id == id;
        }) != 0;
    }

    bool ComputeMesh2D::assignRegionLoops(const FinalizedGeometry2D& finalizedGeometry)
    {
        bool loopsAssigned = true;

        /* For each region seed, find the loop that contains it */
        for ( auto& seed : regionSeeds_)
        {
            const auto& loops = finalizedGeometry.loopThread().loops;
            for (const auto& loop : loops)
            {

                if(!pointInAABB(seed.vertex, loop.get()))
                    continue;
                seed.loops.push_back(loop.get());
            }

            if(seed.loops.empty())
            {
                log("Investigate -- No loops found for region seed ID: " + std::to_string(seed.id) + ", Name: " + seed.name);
                loopsAssigned = false;
            }
            else
                sortLoopsForSeed(seed);
        }


        /* Print the assigned loops for each region seed */
        for(const auto& seed : regionSeeds_)
        {
            log("Region Seed ID: " + std::to_string(seed.id) + ", Name: " + seed.name + ", Type: " +
                (seed.type == RegionSeedType::Live ? "Live" : (seed.type == RegionSeedType::Dead ? "Dead" : "Obstacle")) +
                ", Loops: " + std::to_string(seed.loops.size()) + "->" );

            for( const auto* loop : seed.loops)
            {
                log(loop->name + " ");
            }

        }

        return loopsAssigned;
    }   


    bool ComputeMesh2D::pointInAABB(const RegionPoint2D& point, const GeometryLoop2D* loop)
    {
        return (loop->xmin <= point.x && point.x <= loop->xmax &&
                loop->ymin <= point.y && point.y <= loop->ymax);
    }


    /* Set the logger function for exposing to GUI*/
    void ComputeMesh2D::setLogger(std::function<void (const std::string&)> logger)
    {
        logger_ = std::move(logger);
    }

    void ComputeMesh2D::log(const std::string& message) const
    {
        if(logger_)
        {
            logger_(message);
        }
    }

    void ComputeMesh2D::sortLoopsForSeed(RegionSeed& seed)
    {
        std::sort(seed.loops.begin(), seed.loops.end(),
            [](const GeometryLoop2D* a, const GeometryLoop2D* b)
            {
                double areaA = std::abs(a->signedArea);
                double areaB = std::abs(b->signedArea);
                return areaA < areaB;
            }); 
    }



}