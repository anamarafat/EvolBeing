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

        if (!initializeComputeCells(grid) || 
            !initializeComputeGeometry(geometry))
        {
            clear();
            return false;
        }

        classifyCells(geometry, grid, finalizedGeometry, targetCellSize_);
        compactComputeCells();

        return true;
    }

    bool ComputeMesh2D::initializeComputeCells(const CartesianGrid& grid)
    {
        const std::size_t nCells =
            static_cast<std::size_t>(grid.nx()) * grid.ny();

        if (nCells == 0)
            return false;

        /* blockCapacity represents the number of cells each block can hold */
        /* Set already at compile time in the memory pool */
        const std::size_t blockCapacity =
            cellThread_.pool.blockCapacity();

        const std::size_t nBlocks =
            (nCells + blockCapacity - 1) / blockCapacity;

        cellThread_.pool.reserve(nBlocks);
        cartesianToCompute_.resize(nCells);

        std::size_t cellID = 0;

        for (std::size_t b = 0; b < nBlocks; ++b)
        {
            const PoolIndex blockID =
                cellThread_.pool.allocateBlock();

            ComputeCell2D* block =
                cellThread_.pool.getBlock(blockID);

            for (std::size_t k = 0; k < blockCapacity && cellID < nCells;
                ++k, ++cellID)
            {
                block[k] = ComputeCell2D{};

                block[k].cartesianID =
                    static_cast<PoolIndex>(cellID);

                cartesianToCompute_[cellID] =
                    cellThread_.pool.globalIndex(blockID, k);
            }
        }

        cellThread_.nCells = nCells;

        return true;
    }

    bool ComputeMesh2D::initializeComputeGeometry(const Geometry2D& geometry)
    {
        std::size_t nGeoms = 0;

        // Count valid geometry edges
        for (const auto& edge : geometry.edges())
        {
            if (edge.deleted || !edge.vertex0 || !edge.vertex1)
                continue;

            ++nGeoms;
        }

        const std::size_t blockCapacity =
            geomThread_.pool.blockCapacity();

        const std::size_t nBlocks =
            (nGeoms + blockCapacity - 1) / blockCapacity;

        geomThread_.pool.reserve(nBlocks);
        edgeToCompute_.reserve(nGeoms);

        std::size_t geomID = 0;

        PoolIndex blockID = INVALID_POOL_INDEX;
        ComputeGeom2D* block = nullptr;

        for (const auto& edge : geometry.edges())
        {
            if (edge.deleted || !edge.vertex0 || !edge.vertex1)
                continue;

            const std::size_t k = geomID % blockCapacity;

            if (k == 0)
            {
                blockID = geomThread_.pool.allocateBlock();
                block = geomThread_.pool.getBlock(blockID);
            }

            ComputeGeom2D& g = block[k];

            g.x0 = edge.vertex0->x;
            g.y0 = edge.vertex0->y;
            g.x1 = edge.vertex1->x;
            g.y1 = edge.vertex1->y;

            const double dx = g.x1 - g.x0;
            const double dy = g.y1 - g.y0;

            const double length = std::hypot(dx, dy);

            if (length <= 0.0 || !std::isfinite(length))
                return false;

            g.nx = -dy / length;
            g.ny =  dx / length;

            g.boundaryFlags = edge.boundaryFlags;

            edgeToCompute_[&edge] =
                geomThread_.pool.globalIndex(blockID, k);

            ++geomID;
        }

        geomThread_.nGeoms = geomID;

        return true;
    }

    void ComputeMesh2D::cartesianToComputeCellFlags(const CartesianGrid& grid)
    {
        for (std::uint32_t j = 0; j < grid.ny(); ++j)
        {
            for (std::uint32_t i = 0; i < grid.nx(); ++i)
            {
                const std::size_t cartesianID = static_cast<std::size_t>(j) * grid.nx() + i;
                const PoolIndex computeID = cartesianToCompute_[cartesianID];
                cellThread_.pool.getEntity(computeID).flag =  grid.cellAt(i, j)->flag;
            }
        }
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
        auto visitor = [this, &grid](std::int32_t i, std::int32_t j, 
                               double, double, PoolIndex geomIndex) -> bool
        {
            Cell* cell = grid.cellAt(i, j);
            if (cell)
                setFlag(cell->flag, FLAG_GEOMETRY);
            else
                return false;
            

            const std::size_t cartesianID =
            static_cast<std::size_t>(j) * grid.nx() + i;

            const PoolIndex computeID =
                cartesianToCompute_[cartesianID];

            ComputeCell2D& computeCell =
                cellThread_.pool.getEntity(computeID);


            /*    
            geometryConnectivityPool_.insert(
                computeCell.geometry, geomIndex);
            */

            bool alreadyRegistered = false;

            geometryConnectivityPool_.forEach(
                computeCell.geometry,
                [&](PoolIndex index)
                {
                    if (index == geomIndex)
                        alreadyRegistered = true;
                });

            if (!alreadyRegistered)
            {
                geometryConnectivityPool_.insert(
                    computeCell.geometry, geomIndex);
            }

            return true; // Continue traversal

        };

        auto edgeVisitor = [&visitor](PoolIndex geomIndex)
        {
            return [&visitor, geomIndex](std::int32_t i,
                                        std::int32_t j,
                                        double tEnter,
                                        double tExit)
            {
                return visitor(i, j, tEnter, tExit, geomIndex);
            };
        };
        
        /* Classify Loop Cells only */
        classifyLoopCells(finalizedGeometry, edgeVisitor, gridDescriptor,
                          polyLineMeshed, DDATraversalMode::Conservative);

        /* Flood fill cells */
        classifyComputeCells(grid, gridDescriptor);
            
        /* Classify Remaining Polyline Cells */
        classifyPolyLineCells(geometry, edgeVisitor, gridDescriptor,
                              polyLineMeshed, DDATraversalMode::Conservative);

        cartesianToComputeCellFlags(grid);
    }

    void ComputeMesh2D::compactComputeCells()
    {
        // Remove dead cells
        cellThread_.nCells = 
                    cellThread_.pool.compact(   cellThread_.nCells,
                                                [](const ComputeCell2D& cell)
                                                {
                                                    return cell.flag != FLAG_DEAD;
                                                }
                                            );

        // Invalidate all existing mappings
        std::fill(cartesianToCompute_.begin(),cartesianToCompute_.end(),
                  INVALID_POOL_INDEX);

        // Rebuild mappings using new pool indices
        for (std::size_t k = 0; k < cellThread_.nCells; ++k)
        {
            const PoolIndex computeID = static_cast<PoolIndex>(k);
            const ComputeCell2D& cell = cellThread_.pool.getEntity(computeID);

            cartesianToCompute_[cell.cartesianID] = computeID;
        }
    }

    /* function classifies interior cells using seed, looped geom cells and BFS flood fill*/
    void ComputeMesh2D::classifyComputeCells(CartesianGrid& grid,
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
                                          const edgeVisitorFactory& edgeVisitor, const GridDescriptor2D &gridDescriptor,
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

                    const PoolIndex geomIndex = edgeToCompute_[edge];
                    const auto* v0 = edge->vertex0;
                    const auto* v1 = edge->vertex1;
                    if (v0 == nullptr || v1 == nullptr)
                        continue;
                    
                    TraverseDDA(gridDescriptor, v0->x, v0->y, v1->x, v1->y, 
                                edgeVisitor(geomIndex), mode);

                }
            }
        }
    }


    void ComputeMesh2D::classifyPolyLineCells(const Geometry2D& geometry, const edgeVisitorFactory& edgeVisitor, 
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

                    const PoolIndex geomIndex = edgeToCompute_[edge];
                    const auto* v0 = edge->vertex0;
                    const auto* v1 = edge->vertex1;
                    if (v0 == nullptr || v1 == nullptr)
                        continue;
                    
                    TraverseDDA(gridDescriptor, v0->x, v0->y, v1->x, v1->y, 
                                edgeVisitor(geomIndex), mode);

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

        cellThread_.pool.clear();
        cellThread_.nCells = 0;

        geomThread_.pool.clear();
        geomThread_.nGeoms = 0;

        geometryConnectivityPool_.clear();
        cartesianToCompute_.clear();

        edgeToCompute_.clear();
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