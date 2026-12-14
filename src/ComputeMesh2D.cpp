#include "Geometry2D.hpp"
#include "ComputeMesh2D.hpp"
#include "CartesianGrid.hpp"
#include "SpatialAlgorithms2D.hpp"

#include <iostream>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <queue>

namespace geom
{

    bool ComputeMesh2D::computeMesh(const FinalizedGeometry2D&  finalizedGeometry,
                                    const Geometry2D& geometry,
                                    CartesianGrid& grid)
    {
        clear();
    
        /* find the closed loops for each region */
        if(!assignRegionLoops(finalizedGeometry))
        {
            return false;
        }

        grid.clear(); // Clear any existing mesh data in the CartesianGrid

        /* Generate the Cartesian mesh for the largest seeded loop */
        const GeometryLoop2D* loop = largestSeededLoop();
        if (!generateCartesianComuteMesh(grid, loop, targetCellSize_))
            return false;

        classifyCells(geometry, grid, finalizedGeometry, targetCellSize_);

        return true;
    }

    /* Classify the cells in the starting cartesian grid which contains geometry entities*/
    void ComputeMesh2D::classifyCells(const Geometry2D& geometry, CartesianGrid& grid,
                                      const FinalizedGeometry2D& finalizedGeometry, 
                                      const double cellSize)
    {
        loopPolyLineSet polyLineMeshed;

        /* Grid Descriptor Definition */
        const GridDescriptor2D gridDescriptor{grid.x0(), grid.y0(), 
                                             cellSize, grid.nx(), grid.ny()};
        
        /* call back lamda for updating cell insiide DDA algorithm */
        cellVisitor visitor = [&grid](std::int32_t i, std::int32_t j, 
                                      double, double) -> bool
        {
            Cell* cell = grid.cellAt(i, j);
            if (cell)
                setFlag(cell->flag, FLAG_GEOMETRY);
            else
                return false;
            return true; // Continue traversal
        };
        
        /* Classify Loop Cells only */
        classifyLoopCells(finalizedGeometry, visitor, gridDescriptor,
                          polyLineMeshed, DDATraversalMode::Conservative);

        /* Flood fill cells */
        classifyComputeCells(finalizedGeometry, grid, gridDescriptor);
            
        /* Classify Remaining Polyline Cells */
        classifyPolyLineCells(geometry, visitor, gridDescriptor,
                              polyLineMeshed, DDATraversalMode::Conservative);
    }

    /* function classifies interior cells using seed, looped geom cells and BFS flood fill*/
    void ComputeMesh2D::classifyComputeCells(const FinalizedGeometry2D& finalizedGeometry,
                                             CartesianGrid& grid, 
                                             const GridDescriptor2D& gridDescriptor)
    {
        std::queue<CellIndex2D> cellQueue;
        constexpr std::int32_t di[] = {-1, 1, 0, 0};
        constexpr std::int32_t dj[] = {0, 0, -1, 1};

        auto regionTypeToFlag = [](RegionSeedType type) noexcept -> flagType
        {
            if (type == RegionSeedType::Live)
                return FLAG_ACTIVE;

            return FLAG_DEAD;
        };


        for(const auto& seed : regionSeeds_)
        {

            /* skip if seed is not associated with a loop*/
            const auto* loop = seed.loops.empty() ? nullptr : seed.loops.back();
            if(loop == nullptr)
                continue;

            const auto flag = regionTypeToFlag(seed.type);
            const auto& x = seed.vertex.x;
            const auto& y = seed.vertex.y;

            auto CellCartesianID = pointToCartesianIndex(gridDescriptor,x,y);

            /* initial checks for startuing cell*/
            auto* cell = grid.cellAt(CellCartesianID.i, CellCartesianID.j);
            if(!cell)
            {
                log("Could not find cell containing seed "+ seed.name);
                return;
            }

            if(hasFlag(cell->flag, FLAG_GEOMETRY))
            {
                log("Cell " +  std::to_string(cell->id) + " containing seed "+ seed.name + 
                     " is a geometry cell");
                return;
            }

            setFlag(cell->flag, flag);
            cellQueue.push(CellCartesianID);

            /*flood fill*/
            while(!cellQueue.empty())
            {
                auto current = cellQueue.front();
                cellQueue.pop();

                for (int k = 0; k < 4; ++k)
                { 
                    auto next_i = current.i + di[k];   
                    auto next_j = current.j + dj[k];   

                    auto* nextCell = grid.cellAt(next_i, next_j);
                    if(!nextCell)
                        continue;

                    /*skip already flagged*/
                    if(hasFlag(nextCell->flag, flag))
                        continue;

                    setFlag(nextCell->flag, flag);

                    /* terminate */
                    if(hasFlag(nextCell->flag, FLAG_GEOMETRY))
                    {
                        setFlag(nextCell->flag, FLAG_ACTIVE);
                        continue;
                    }
                    cellQueue.push({next_i, next_j});
                }
            }
        }
    }

    void ComputeMesh2D::classifyLoopCells(const FinalizedGeometry2D& finalizedGeometry,
                                          cellVisitor& visitor, const GridDescriptor2D &gridDescriptor,
                                          loopPolyLineSet &polyLineMeshed, DDATraversalMode mode)
    {

        const auto& loops = finalizedGeometry.loopThread().loops;
        for (const auto& loop : loops)
        {

            for(const auto* polyline : loop->polylines )
            {
                if(polyline == nullptr || polyline->deleted)
                    continue;

                /* insert polyline. Check the status of the return*/
                if(!polyLineMeshed.insert(polyline).second)
                    continue;

                for(const auto* edge : polyline->edges)
                {
                    if(edge == nullptr ||edge->deleted)
                        continue;

                    const auto* v0 = edge->vertex0;
                    const auto* v1 = edge->vertex1;
                    if (v0 == nullptr || v1 == nullptr)
                        continue;
                    
                    TraverseDDA(gridDescriptor, v0->x, v0->y, v1->x, v1->y, 
                                visitor, mode);

                }
            }
        }
    }


    void ComputeMesh2D::classifyPolyLineCells(const Geometry2D& geometry, cellVisitor& visitor, 
                                              const GridDescriptor2D &gridDescriptor,
                                              loopPolyLineSet &polyLineMeshed, DDATraversalMode mode)
    {

        for (const auto& thread : geometry.threads())
        {
            for(const auto* polyline : thread.polylines )
            {
                if(polyline == nullptr || polyline->deleted)
                    continue;

                if(!polyLineMeshed.insert(polyline).second)
                    continue;
                
                for(const auto* edge : polyline->edges)
                {
                    if(edge == nullptr ||edge->deleted)
                        continue;

                    const auto* v0 = edge->vertex0;
                    const auto* v1 = edge->vertex1;
                    if (v0 == nullptr || v1 == nullptr)
                        continue;
                    
                    TraverseDDA(gridDescriptor, v0->x, v0->y, v1->x, v1->y, 
                                visitor, mode);

                }
            }
        }
    }

    bool ComputeMesh2D::generateCartesianComuteMesh(CartesianGrid& grid, const GeometryLoop2D* loop,
                                                    const double cellSize)
    {

        log("Largest Seeded Loop: " + (loop ? loop->name : "None"));

        /* return early if no seeded loop is found */
        if(loop == nullptr)
        {
            log("No seeded loops found. Cannot generate Cartesian mesh.");
                return false;
        }

        /* Determine the bounding box of the largest loop */
        double xmin = loop->xmin;
        double xmax = loop->xmax;       
        double ymin = loop->ymin;
        double ymax = loop->ymax;

        /* Calculate the number of cells in x and y directions */
        std::uint32_t nx = static_cast<std::uint32_t>(std::ceil((xmax - xmin) / cellSize));
        std::uint32_t ny = static_cast<std::uint32_t>(std::ceil((ymax - ymin) / cellSize)); 

        /* Generate the Cartesian grid */
        grid.generate(nx, ny, cellSize, xmin, ymin);

        return true;
    }

    const GeometryLoop2D* ComputeMesh2D::largestSeededLoop()
    {
        const GeometryLoop2D* largestloop = nullptr;
        double maxArea = 0.0;

        for(const auto& seed : regionSeeds_)
        {
            const auto* loop = seed.loops.empty() ? nullptr : seed.loops.back();
            if(loop == nullptr)
                continue;

            if (loop->signedArea > maxArea)
            {
                maxArea = loop->signedArea;
                largestloop = loop; 
            }
        }

        return largestloop;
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