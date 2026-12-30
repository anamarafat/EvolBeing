#pragma once
#include "Geometry2D.hpp"
#include "CartesianGrid.hpp"
#include "ComputeEntities2D.hpp"
#include "ComputeMeshValidation.hpp"

#include <functional>
#include <unordered_set>
#include <unordered_map>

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

    struct ComputeCellThread
    {
        MemoryPool<ComputeCell2D, 256> pool;
        std::size_t nCells = 0;
    };

    struct ComputeGeomThread
    {
        MemoryPool<ComputeGeom2D, 128> pool;
        std::size_t nGeoms = 0;
    };

    struct GridDescriptor2D;
    enum class DDATraversalMode;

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

            // Read-only validation of the generated, compacted mesh.
            ComputeMeshValidationReport validateComputeMesh(
                const CartesianGrid& grid, const Geometry2D& geometry) const;

            /* Debugging and logging */
            void setLogger(std::function<void(const std::string&)> logger);

        private:
            
            using ddaVisitor = std::function<bool(std::int32_t, std::int32_t, 
                                                  double, double)>;
            using edgeVisitorFactory = std::function<ddaVisitor(PoolIndex)>;
            using loopPolyLineSet = std::unordered_set<const Polyline2D*>;

            std::function<void(const std::string&)> logger_;
            void log(const std::string& message) const;
            bool assignRegionLoops(const FinalizedGeometry2D& finalizedGeometry);
            bool pointInAABB(const RegionPoint2D& point, const GeometryLoop2D* loop);
            void sortLoopsForSeed(RegionSeed& seed);
            bool generateCartesianComuteMesh(CartesianGrid& grid, const GeometryLoop2D* loop,
                                             const double cellSize);
            const GeometryLoop2D* largestSeededLoop();
            bool initializeComputeCells(const CartesianGrid& grid);
            bool initializeComputeGeometry(const Geometry2D& geometry);
            void classifyCells(const Geometry2D& geometry, CartesianGrid& grid,
                               const FinalizedGeometry2D& finalizedGeometry, const double cellSize);
            void classifyLoopCells(const FinalizedGeometry2D& finalizedGeometry, 
                                   const edgeVisitorFactory& edgeVisitor, const GridDescriptor2D &gridDescriptor,
                                   loopPolyLineSet &polyLineMeshed, DDATraversalMode mode);
            void classifyPolyLineCells(const Geometry2D& geometry, const edgeVisitorFactory& edgeVisitor, 
                                       const GridDescriptor2D &gridDescriptor,
                                       loopPolyLineSet &polyLineMeshed, DDATraversalMode mode);
            void classifyComputeCells(CartesianGrid& grid, const GridDescriptor2D& gridDescriptor);
            void cartesianToComputeCellFlags(const CartesianGrid& grid);
            void compactComputeCells();

            double targetCellSize_ = 1.0;
            std::vector<RegionSeed> regionSeeds_;
            std::uint32_t nextRegionId_ = 1;
            ComputeCellThread cellThread_;
            ComputeGeomThread geomThread_;
            ConnectivityPool<4> geometryConnectivityPool_;
            std::vector<PoolIndex> cartesianToCompute_;
            std::unordered_map<const GeometryEdge2D*, PoolIndex> edgeToCompute_;

    };

}