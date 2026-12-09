#pragma once
#include "Geometry2D.hpp"
#include "CartesianGrid.hpp"

#include <functional>

namespace geom
{
    enum class RegionSeedType { Live, Dead, Obstacle };

    struct RegionPoint2D
    {
        double x = 0.0;
        double y = 0.0;
    };

    struct RegionSeed
    {
        std::uint32_t id;
        std::string name;
        RegionPoint2D vertex;
        RegionSeedType type;
        std::vector<const GeometryLoop2D*> loops;
    };

    class ComputeMesh2D
    {

        public:

            /* launch without parameters + no copying and no assignment */
            ComputeMesh2D() = default;
            ComputeMesh2D(const ComputeMesh2D&) = delete;
            ComputeMesh2D& operator=(const ComputeMesh2D&) = delete;

            bool computeMesh(const FinalizedGeometry2D& finalizedGeometry, 
                             const Geometry2D& geometry, CartesianGrid& grid);

            std::vector<RegionSeed>& regionSeeds() noexcept { return regionSeeds_; }
            const std::vector<RegionSeed>& regionSeeds() const noexcept { return regionSeeds_; }
            std::uint32_t nextRegionId() const noexcept { return nextRegionId_; }
            std::uint32_t allocateRegionId() noexcept { return nextRegionId_++; }


            double targetCellSize() const noexcept { return targetCellSize_; }
            void setTargetCellSize(double size);
            bool removeRegion(std::uint32_t id);

            // Clear compute mesh data
            void clear() noexcept;

            /* Debugging and logging */
            void setLogger(std::function<void(const std::string&)> logger);

        private:
            std::function<void(const std::string&)> logger_;
            void log(const std::string& message) const;
            bool assignRegionLoops(const FinalizedGeometry2D& finalizedGeometry);
            bool pointInAABB(const RegionPoint2D& point, const GeometryLoop2D* loop);
            void sortLoopsForSeed(RegionSeed& seed);
            bool generateCartesianComuteMesh(CartesianGrid& grid, const GeometryLoop2D* loop,
                                             const double cellSize);
            const GeometryLoop2D* largestSeededLoop();
            void classifyGeometryCells(const Geometry2D& geometry, 
                                       CartesianGrid& grid, const double cellSize);
            
            double targetCellSize_ = 1.0;
            std::vector<RegionSeed> regionSeeds_;
            std::uint32_t nextRegionId_ = 1;


    };

}