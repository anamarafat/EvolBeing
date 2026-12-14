#pragma once

#include <cstdint>
#include <vector>
#include <functional>
#include <cmath>
#include <algorithm>
#include <limits>

namespace geom
{

    struct GridDescriptor2D
    {
        double x0 = 0.0;
        double y0 = 0.0;
        double cellSize = 1.0;
        std::uint32_t nx = 0;
        std::uint32_t ny = 0;
    };

    enum class DDATraversalMode
    {
        Standard,
        Conservative
    };

    struct CellIndex2D
    {
        int32_t i;
        int32_t j;
    };

    /* Find Cartesian indices */
    inline CellIndex2D pointToCartesianIndex(const GridDescriptor2D& grid,
                                             const double x, const double y)
    {
        CellIndex2D CartesianGridID;
        CartesianGridID.i  = static_cast<std::int32_t>(
                 std::floor((x - grid.x0) / grid.cellSize));
        CartesianGridID.j = static_cast<std::int32_t>(
                 std::floor((y - grid.y0) / grid.cellSize));
        return CartesianGridID;
    }

    inline int32_t sign(double x)
    {
        return (x >= 0) ? ((x > 0)? 1:0) : -1;
    }

    inline bool isValidCellIndex(const GridDescriptor2D& grid, std::int32_t i, std::int32_t j)
    {
        return (i >= 0 && i < static_cast<std::int32_t>(grid.nx) && j >= 0 && 
        j < static_cast<std::int32_t>(grid.ny));
    }

    inline bool isInteger(const double x)
    {       
        return std::floor(x) == x;
    }

    inline std::vector<std::int32_t> getTouchingIndices(const double x)
    {
        std::vector<std::int32_t> indices;
        if(isInteger(x))
        {
            indices.push_back(static_cast<std::int32_t>(std::round(x)));
            indices.push_back(static_cast<std::int32_t>(std::round(x)-1));
        }
        else
            indices.push_back(static_cast<std::int32_t>(std::floor(x)));
    
        return indices;
    }

    inline std::vector<CellIndex2D> getTouchingCells(const GridDescriptor2D& grid,
                                                     double u, double v)
    {
        std::vector<CellIndex2D> cells;

        const auto I = getTouchingIndices(u);
        const auto J = getTouchingIndices(v);
        for(const auto& i : I)
        {
            for(const auto& j : J)
            {
                if(isValidCellIndex(grid, i, j))
                {
                    cells.push_back({i, j});
                }
            }
        }
        return cells;
    }


    inline std::vector<CellIndex2D> getTraverseCells(const GridDescriptor2D& grid,
                                                    std::int32_t iStart, std::int32_t jStart,
                                                    bool alongX, bool alongY, double us, double vs,
                                                    DDATraversalMode mode)
    {
        std::vector<CellIndex2D> cells;
        std::vector<std::int32_t> iIndices;
        std::vector<std::int32_t> jIndices;

        iIndices.push_back(iStart);
        jIndices.push_back(jStart);

        if(mode == DDATraversalMode::Conservative)
        {
            if(alongX)
            {
                auto k = static_cast<std::int32_t>(std::round(vs));
                jIndices = { (k-1), k };

            }

            if(alongY)
            {
                auto k = static_cast<std::int32_t>(round(us));
                iIndices = { (k-1), k };
            }
        }

        for(const auto& i : iIndices)
        {
            for(const auto& j : jIndices)
            {
                if(isValidCellIndex(grid, i, j))
                {
                    cells.push_back({i, j});
                }
            }
        }

        return cells;
    }

    template<typename Visitor>
    void TraverseDDA(const GridDescriptor2D& grid, double xstart, double ystart,
                     double xend, double yend, Visitor&& visitor,
                     DDATraversalMode mode)
    {
        double h = grid.cellSize;
        double dx = xend - xstart;
        double dy = yend - ystart;
        double us = (xstart - grid.x0)/h;
        double vs = (ystart - grid.y0)/h;
        double ue = (xend - grid.x0)/h; 
        double ve = (yend - grid.y0)/h;

        /* Set tolerance grid size aware tolerance */
        const double tolerance = 1.0e-12*grid.cellSize;
        const bool zerodx = std::abs(dx) < tolerance;
        const bool zerody = std::abs(dy) < tolerance;
        bool startOnVerticalFace = isInteger(us);
        bool startOnHorizontalFace  = isInteger(vs);
        const bool alongXface = zerody && startOnHorizontalFace;
        const bool alongYface = zerodx && startOnVerticalFace;

        const int32_t stepX = zerodx ? 0 : sign(dx);
        const int32_t stepY = zerody ? 0 : sign(dy);

        /* Find the starting and ending cartesian cell indices */
        std::int32_t iStart = static_cast<std::int32_t>(std::floor(us));
        std::int32_t jStart = static_cast<std::int32_t>(std::floor(vs));

        /* Adjust starting indices if they lie on grid boundaries */
        if (us == std::floor(us) && stepX < 0)
            --iStart;

        if (vs == std::floor(vs) && stepY < 0)
            --jStart;

        iStart = std::clamp(iStart, 0, static_cast<int32_t>(grid.nx) - 1);
        jStart = std::clamp(jStart, 0, static_cast<int32_t>(grid.ny) - 1);
        
        const double tDeltaX = zerodx ? std::numeric_limits<double>::infinity() : std::abs(h/dx);
        const double tDeltaY = zerody ? std::numeric_limits<double>::infinity() : std::abs(h/dy);
        double tMaxX = zerodx ? std::numeric_limits<double>::infinity() :
                       (stepX > 0 ? (iStart + 1) - us : us - iStart) * tDeltaX;
        double tMaxY = zerody ? std::numeric_limits<double>::infinity() :
                       (stepY > 0 ? (jStart + 1) - vs : vs - jStart) * tDeltaY;


        /* helper function to visit the cells*/
        auto visitCell = [&](std::int32_t i, std::int32_t j, 
                             double tEnter, double tExit) -> bool
        {
            /* An invalid cell skipped by returning true. Not end dda */
            if(!isValidCellIndex(grid, i, j))
                return true;
            return visitor(i,j, tEnter, tExit);
        };

        /*zero length geometry*/
        if(zerodx && zerody)
        {
            if(mode == DDATraversalMode::Conservative)
            {
                auto touchingCells = getTouchingCells(grid, us, vs);
                for(const auto& cellindstouching : touchingCells)
                     if(!visitCell(cellindstouching.i, cellindstouching.j, 0.0, 0.0))
                        return;
            }
            else
                if(!visitCell(iStart, jStart, 0.0, 0.0))
                    return;
            return;
        }

        double tEnter = 0.0;
        double tExit = 0.0;
        bool firstIter = true;

        while (isValidCellIndex(grid, iStart, jStart))
        {
            tExit = std::min({tMaxX, tMaxY, 1.0});  
            auto currentCells = getTraverseCells(grid, iStart, jStart, 
                                                 alongXface, alongYface, us, vs, mode);


            /* for the first iteration check cell touchings in current */
            if(firstIter && (mode == DDATraversalMode::Conservative))
            {
                auto touchingCells = getTouchingCells(grid, us, vs);

                for(const auto& cellindstouching : touchingCells)
                {
                    bool found = false;

                    for(const auto& cellindscurrent : currentCells)
                    {
                        if(cellindstouching.i == cellindscurrent.i && 
                           cellindstouching.j == cellindscurrent.j)
                        {
                            found = true;
                        }
                    }

                    if(!found)
                    {
                        if (!visitCell(cellindstouching.i, cellindstouching.j, 0.0, 0.0))
                            return;
                    }
                }
                firstIter = false;
            }

            /* visti current cells*/
            for(const auto& cell : currentCells)
                if(!visitCell(cell.i, cell.j, tEnter, tExit))
                    return;

            /* return if tExit reached*/
            if(tExit >= 1.0)
            {
                if(mode == DDATraversalMode::Conservative)
                {
                    auto touchingCells = getTouchingCells(grid, ue, ve);
                    for(const auto& cellindstouching : touchingCells)
                    {
                        bool found = false;

                        for(const auto& cellindscurrent : currentCells)
                        {
                            if(cellindstouching.i == cellindscurrent.i && 
                               cellindstouching.j == cellindscurrent.j)
                            {
                                found = true;
                            }
                        }

                        if(!found)
                        {
                            if (!visitCell(cellindstouching.i, cellindstouching.j, 1.0, 1.0))
                                return;
                        }
                    }
                }
                return;
            }

            if (tMaxX < tMaxY)
            {
                iStart += stepX;
                tMaxX += tDeltaX;
            }
            else if (tMaxX > tMaxY)
            {
                jStart += stepY;
                tMaxY += tDeltaY;
            }
            else 
            {
                /* corner */
                if(mode == DDATraversalMode::Conservative)
                {
                    if(!visitCell(iStart + stepX, jStart, tEnter, tExit))
                        return;
                    if(!visitCell(iStart , jStart + stepY, tEnter, tExit))
                        return;
                }

                iStart += stepX;
                jStart += stepY;
                tMaxX += tDeltaX;
                tMaxY += tDeltaY;
            }
            tEnter = tExit;
        }
    }


}