#include "ComputeMesh2D.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace geom
{
    namespace
    {
        // Report a bounded number of diagnostic messages even for large meshes.
        void fail(ComputeMeshCheck& check, std::string message)
        {
            if (check.failures == 0)
                check.firstError = std::move(message);
            ++check.failures;
        }

        template<typename Pool>
        bool hasDenseStorage(const Pool& pool, std::size_t count)
        {
            const auto capacity = pool.blockCapacity();
            const auto blocks = count / capacity + (count % capacity != 0);
            return count <= pool.storageSize() &&
                   count <= INVALID_POOL_INDEX &&
                   pool.blockCount() == blocks &&
                   pool.activeBlockCount() == blocks;
        }

        // Independent segment/closed-cell intersection check, not another DDA.
        // Allow roundoff at faces and corners in the conservative traversal.
        bool segmentTouchesCell(const ComputeGeom2D& edge,
                                const CartesianGrid& grid, PoolIndex cartesianID)
        {
            const auto i = cartesianID % grid.nx();
            const auto j = cartesianID / grid.nx();
            const double h = grid.cellSize();
            const double xmin = grid.x0() + static_cast<double>(i) * h;
            const double ymin = grid.y0() + static_cast<double>(j) * h;
            const double xmax = xmin + h;
            const double ymax = ymin + h;

            const double scale = std::max({
                std::abs(edge.x0), std::abs(edge.y0),
                std::abs(edge.x1), std::abs(edge.y1),
                std::abs(xmin), std::abs(ymin),
                std::abs(xmax), std::abs(ymax), h
            });
            const double tolerance = 1.0e-12 * h +
                64.0 * std::numeric_limits<double>::epsilon() * scale;

            double enter = 0.0, exit = 1.0;
            const auto clipAxis = [&](double start, double end,
                                      double lower, double upper)
            {
                lower -= tolerance;
                upper += tolerance;
                const double delta = end - start;
                if (delta == 0.0)
                    return start >= lower && start <= upper;
                double t0 = (lower - start) / delta;
                double t1 = (upper - start) / delta;
                if (t0 > t1)
                    std::swap(t0, t1);
                enter = std::max(enter, t0);
                exit = std::min(exit, t1);
                return enter <= exit;
            };

            return clipAxis(edge.x0, edge.x1, xmin, xmax) &&
                   clipAxis(edge.y0, edge.y1, ymin, ymax);
        }
    }

    ComputeMeshValidationReport ComputeMesh2D::validateComputeMesh(
        const CartesianGrid& grid, const Geometry2D& geometry) const
    {
        ComputeMeshValidationReport report;
        report.checks.reserve(7);
        auto& summary = report.summary;
        const auto& cells = cellThread_.pool;
        const auto& geoms = geomThread_.pool;
        const auto& connectivity = geometryConnectivityPool_;

        summary.nCartesianCells = grid.cellCount();
        summary.nComputeCells = cellThread_.nCells;
        summary.nComputeGeoms = geomThread_.nGeoms;
        summary.cellStorageBytes = cells.storageBytes();
        summary.geomStorageBytes = geoms.storageBytes();
        summary.connectivityStorageBytes = connectivity.storageBytes();

        report.checks.push_back({"Pool storage and logical entity counts", 0, {}});
        auto& storage = report.checks.back();
        const std::size_t expectedCartesian =
            static_cast<std::size_t>(grid.nx()) * grid.ny();
        if (grid.nx() == 0 || grid.ny() == 0 ||
            expectedCartesian != summary.nCartesianCells ||
            expectedCartesian > INVALID_POOL_INDEX ||
            !std::isfinite(grid.cellSize()) || grid.cellSize() <= 0.0 ||
            !std::isfinite(grid.x0()) || !std::isfinite(grid.y0()))
            fail(storage, "Invalid or empty Cartesian grid");
        if (!hasDenseStorage(cells, cellThread_.nCells))
            fail(storage, "ComputeCell pool does not match its logical count");
        if (!hasDenseStorage(geoms, geomThread_.nGeoms))
            fail(storage, "ComputeGeom pool does not match its logical count");

        // Do not access entities when the underlying storage/counts are unsafe.
        if (storage.failures != 0)
            return report;

        report.checks.push_back({"Cell compaction, flags and Cartesian mapping", 0, {}});
        auto& mapping = report.checks.back();
        const bool mapSizeValid = cartesianToCompute_.size() == expectedCartesian;
        if (!mapSizeValid)
            fail(mapping, "Cartesian-to-compute mapping has the wrong size");

        for (std::uint32_t j = 0; j < grid.ny(); ++j)
        {
            for (std::uint32_t i = 0; i < grid.nx(); ++i)
            {
                const std::size_t id = static_cast<std::size_t>(j) * grid.nx() + i;
                const Cell* cart = grid.cellAt(i, j);
                if (!cart)
                {
                    fail(mapping, "Missing Cartesian cell " + std::to_string(id));
                    continue;
                }

                const bool dead = cart->flag == FLAG_DEAD;
                if (dead)
                    ++summary.nCartesianDeadCells;
                if (!mapSizeValid)
                    continue;

                const PoolIndex computeID = cartesianToCompute_[id];
                if (dead)
                {
                    if (computeID != INVALID_POOL_INDEX)
                        fail(mapping, "Dead Cartesian cell " + std::to_string(id) +
                                      " still has a compute index");
                    continue;
                }

                if (computeID >= summary.nComputeCells)
                {
                    fail(mapping, "Retained Cartesian cell " + std::to_string(id) +
                                  " has an invalid compute index");
                    continue;
                }

                const auto& cell = cells.getEntity(computeID);
                if (cell.cartesianID != id || cell.flag != cart->flag)
                    fail(mapping, "Cartesian cell " + std::to_string(id) +
                                  " has a mismatched compute ID or flags");
            }
        }

        if (summary.nComputeCells != expectedCartesian - summary.nCartesianDeadCells)
            fail(mapping, "Compute cell count differs from the retained Cartesian count");

        for (std::size_t k = 0; k < summary.nComputeCells; ++k)
        {
            const auto& cell = cells.getEntity(static_cast<PoolIndex>(k));
            if (cell.flag == FLAG_DEAD)
                fail(mapping, "Dead cell remains at compute index " + std::to_string(k));
            if (cell.cartesianID >= expectedCartesian ||
                (mapSizeValid && cartesianToCompute_[cell.cartesianID] != k))
                fail(mapping, "Invalid reverse mapping at compute index " + std::to_string(k));

            if (hasFlag(cell.flag, FLAG_ACTIVE))
                ++summary.nComputeActiveCells;
            if (hasFlag(cell.flag, FLAG_GEOMETRY))
                ++summary.nComputeGeometryCells;
            if (cell.geometry.count != 0)
                ++summary.nComputeCellsWithGeoms;
            summary.nGeometryReferences += cell.geometry.count;
        }

        report.checks.push_back({"Geometry count, unique source mapping and boundary flags", 0, {}});
        auto& source = report.checks.back();
        std::vector<std::uint8_t> mapped(summary.nComputeGeoms, 0);
        std::size_t validEdges = 0;
        for (const auto& edge : geometry.edges())
        {
            if (edge.deleted || !edge.vertex0 || !edge.vertex1)
                continue;
            ++validEdges;

            const auto it = edgeToCompute_.find(&edge);
            if (it == edgeToCompute_.end() || it->second >= summary.nComputeGeoms)
            {
                fail(source, "Missing or invalid pool index for source edge " +
                             std::to_string(edge.id));
                continue;
            }

            const PoolIndex index = it->second;
            if (mapped[index] != 0)
                fail(source, "Multiple source edges map to geometry index " +
                             std::to_string(index));
            mapped[index] = 1;

            const auto& g = geoms.getEntity(index);
            if (edge.vertex0->deleted || edge.vertex1->deleted ||
                g.x0 != edge.vertex0->x || g.y0 != edge.vertex0->y ||
                g.x1 != edge.vertex1->x || g.y1 != edge.vertex1->y ||
                g.boundaryFlags != edge.boundaryFlags)
                fail(source, "Endpoint or boundary flag mismatch for source edge " +
                             std::to_string(edge.id));
        }

        if (validEdges != summary.nComputeGeoms ||
            edgeToCompute_.size() != validEdges)
            fail(source, "Source edge count, mapping size and compute geometry count differ");

        if (std::find(mapped.begin(), mapped.end(), 0) != mapped.end())
            fail(source, "A compute geometry has no matching source edge");

        report.checks.push_back({"Geometry endpoints and unit normals", 0, {}});
        auto& normals = report.checks.back();
        std::vector<std::uint8_t> validGeometry(summary.nComputeGeoms, 0);
        constexpr double normalTolerance = 1.0e-10;
        for (std::size_t k = 0; k < summary.nComputeGeoms; ++k)
        {
            const auto& edge = geoms.getEntity(static_cast<PoolIndex>(k));
            const double dx = edge.x1 - edge.x0;
            const double dy = edge.y1 - edge.y0;
            const double length = std::hypot(dx, dy);
            if (!(length > 0.0) || !std::isfinite(length))
            {
                fail(normals, "Zero-length or non-finite geometry " + std::to_string(k));
                continue;
            }

            validGeometry[k] = 1;
            const double normalLength = std::hypot(edge.nx, edge.ny);
            const double dot = edge.nx * (dx / length) + edge.ny * (dy / length);
            if (!std::isfinite(normalLength) || !std::isfinite(dot) ||
                std::abs(normalLength - 1.0) > normalTolerance ||
                std::abs(dot) > normalTolerance)
                fail(normals, "Invalid unit normal for geometry " + std::to_string(k));
        }

        // A bounded walk through each actual connectivity chain. Checking every
        // block ID before dereferencing also catches cycles and shared blocks.
        ComputeMeshCheck chains{"Geometry flags, connectivity chains and block ownership", 0, {}};
        ComputeMeshCheck indices{"Valid and unique geometry indices per cell", 0, {}};
        ComputeMeshCheck intersections{"Listed geometry intersects its Cartesian cell", 0, {}};

        std::vector<std::uint8_t> usedBlocks(connectivity.blockCount(), 0);
        std::size_t nUsedBlocks = 0;
        // Last cell in which a geometry index was encountered. Avoids creating
        // an unordered_set for each cell, and allows legitimate cross-cell sharing.
        std::vector<std::size_t> lastSeen(summary.nComputeGeoms, summary.nComputeCells);

        for (std::size_t k = 0; k < summary.nComputeCells; ++k)
        {
            const auto& cell = cells.getEntity(static_cast<PoolIndex>(k));
            const auto& list = cell.geometry;
            const bool occupied = list.count != 0;
            if (hasFlag(cell.flag, FLAG_GEOMETRY) != occupied)
                fail(chains, "Geometry flag/count mismatch at compute cell " + std::to_string(k));

            if (!occupied)
            {
                if (list.firstBlock != INVALID_POOL_INDEX)
                    fail(chains, "Empty list has a first block at compute cell " + std::to_string(k));
                continue;
            }

            PoolIndex blockID = list.firstBlock;
            std::size_t remaining = list.count;
            bool validChain = true;
            while (remaining != 0)
            {
                if (blockID >= usedBlocks.size() || usedBlocks[blockID] != 0)
                {
                    fail(chains, "Invalid, repeated or shared block at compute cell " +
                                 std::to_string(k));
                    validChain = false;
                    break;
                }

                const ConnectivityPool<4>::Block* block = nullptr;
                try
                {
                    block = connectivity.getBlock(blockID);
                }
                catch (const std::out_of_range&)
                {
                    fail(chains, "Released connectivity block at compute cell " +
                                 std::to_string(k));
                    validChain = false;
                    break;
                }

                usedBlocks[blockID] = 1;
                ++nUsedBlocks;
                const std::size_t nItems = std::min(remaining, std::size(block->indices));
                for (std::size_t i = 0; i < nItems; ++i)
                {
                    const PoolIndex index = block->indices[i];
                    if (index >= summary.nComputeGeoms)
                    {
                        fail(indices, "Invalid geometry index " + std::to_string(index) +
                                      " at compute cell " + std::to_string(k));
                        continue;
                    }
                    if (lastSeen[index] == k)
                        fail(indices, "Duplicate geometry index " + std::to_string(index) +
                                      " at compute cell " + std::to_string(k));
                    if (lastSeen[index] == summary.nComputeCells)
                        ++summary.nReferencedGeoms;
                    lastSeen[index] = k;

                    if (cell.cartesianID < expectedCartesian && validGeometry[index] &&
                        !segmentTouchesCell(geoms.getEntity(index), grid, cell.cartesianID))
                        fail(intersections, "Geometry " + std::to_string(index) +
                                            " does not touch Cartesian cell " +
                                            std::to_string(cell.cartesianID));
                }
                remaining -= nItems;
                blockID = block->nextBlock;
            }

            if (validChain && blockID != INVALID_POOL_INDEX)
                fail(chains, "Connectivity chain is longer than its count at compute cell " +
                             std::to_string(k));
        }

        if (nUsedBlocks != connectivity.activeBlockCount())
            fail(chains, "Allocated connectivity blocks are not all owned by exactly one cell");

        report.checks.push_back(std::move(chains));
        report.checks.push_back(std::move(indices));
        report.checks.push_back(std::move(intersections));
        summary.complete = true;
        return report;
    }
}
