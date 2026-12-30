#include "ComputeMesh2D.hpp"

#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace
{
    void require(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    geom::PolylineID addPolyline(
        geom::Geometry2D& geometry, geom::GeometryThreadID thread,
        std::initializer_list<std::pair<double, double>> points, bool closed)
    {
        const auto poly = geometry.createPolyline();
        for (const auto& [x, y] : points)
            geometry.appendVertexToPolyline(poly, geometry.addVertex(x, y));
        if (closed)
            geometry.closePolyline(poly);
        require(geometry.assignPolylineToThread(poly, thread), "Thread assignment failed");
        return poly;
    }

    void requireValid(const geom::ComputeMeshValidationReport& report)
    {
        for (const auto& check : report.checks)
            if (check.failures != 0)
                std::cerr << check.name << ": " << check.firstError
                          << " (" << check.failures << " issues)\n";
        require(report.passed(), "Generated mesh validation failed");
    }

    void testCompactedMesh()
    {
        using namespace geom;
        Geometry2D geometry;
        const auto thread = geometry.createThread("Walls");
        require(geometry.setThreadProperties(thread, GeometryType::Wall, true, 0x336699),
                "Thread properties failed");

        // Offset grid, with a rectangular hole and an open internal diagonal.
        addPolyline(geometry, thread, {{-4, 7}, {20, 7}, {20, 31}, {-4, 31}}, true);
        const auto inner = addPolyline(geometry, thread,
            {{0, 11}, {16, 11}, {16, 27}, {0, 27}}, true);
        addPolyline(geometry, thread, {{-3, 8}, {-1, 10}}, false);

        FinalizedGeometry2D finalized;
        require(finalized.finalize(geometry), "Geometry finalization failed");
        require(finalized.loopCount() == 2, "Expected two closed loops");

        CartesianGrid grid;
        ComputeMesh2D mesh;
        mesh.regionSeeds().push_back({mesh.allocateRegionId(), "Live", {-1.5, 20.5},
                                      RegionSeedType::Live, {}});
        mesh.setTargetCellSize(1.0);
        require(mesh.computeMesh(finalized, geometry, grid), "Compute mesh generation failed");

        auto report = mesh.validateComputeMesh(grid, geometry);
        requireValid(report);
        const auto& s = report.summary;
        require(s.nCartesianCells == 576, "Incorrect Cartesian cell count");
        require(s.nCartesianDeadCells == 196 && s.nComputeCells == 380,
                "Incorrect dead cell compaction");
        require(s.nComputeGeoms == 9 && s.nReferencedGeoms == 9,
                "Incorrect geometry count or missing geometry references");
        require(s.nComputeGeometryCells == s.nComputeCellsWithGeoms &&
                s.nComputeCellsWithGeoms == 226, "Incorrect geometry occupancy count");
        require(s.nComputeActiveCells == 316,
                "Incorrect active cell count or geometry-only cell retention");
        require(s.nGeometryReferences > s.nComputeCellsWithGeoms,
                "Expected cells containing multiple geometry edges");
        require(s.cellStorageBytes == 2 * 256 * sizeof(ComputeCell2D),
                "Compacted compute storage has the wrong block count");

        // Detect stale/mismatched Cartesian flags without changing the validator.
        auto* deadCell = grid.cellAt(12, 12);
        require(deadCell && deadCell->flag == FLAG_DEAD, "Expected a dead cell in hole");
        deadCell->flag = FLAG_ACTIVE;
        require(!mesh.validateComputeMesh(grid, geometry).passed(),
                "Validator accepted an active Cartesian cell without a compute mapping");
        deadCell->flag = FLAG_DEAD;

        auto* activeCell = grid.cellAt(2, 13);
        require(activeCell && activeCell->flag == FLAG_ACTIVE, "Expected an active cell");
        activeCell->flag = FLAG_DEAD;
        require(!mesh.validateComputeMesh(grid, geometry).passed(),
                "Validator accepted stale flags or a dead Cartesian mapping");
        activeCell->flag = FLAG_ACTIVE;

        // A changed source boundary flag must not match the old geometry pool.
        auto& edge = geometry.edges()[0];
        const auto savedFlag = edge.boundaryFlags;
        edge.boundaryFlags = GEOM_EXIT;
        require(!mesh.validateComputeMesh(grid, geometry).passed(),
                "Validator accepted stale boundary flags");
        edge.boundaryFlags = savedFlag;
        requireValid(mesh.validateComputeMesh(grid, geometry));

        // Preserve the Cartesian flags but shift the spatial grid. A valid
        // index and flag are not sufficient: the referenced edge must touch
        // the actual cell.
        CartesianGrid shifted;
        shifted.generate(grid.nx(), grid.ny(), grid.cellSize(), grid.x0() + 100.0, grid.y0());
        for (std::uint32_t j = 0; j < grid.ny(); ++j)
            for (std::uint32_t i = 0; i < grid.nx(); ++i)
                shifted.cellAt(i, j)->flag = grid.cellAt(i, j)->flag;
        const auto displaced = mesh.validateComputeMesh(shifted, geometry);
        bool foundWrongIntersection = false;
        for (const auto& check : displaced.checks)
            if (check.firstError.find("does not touch Cartesian cell") != std::string::npos)
                foundWrongIntersection = true;
        require(!displaced.passed() && foundWrongIntersection,
                "Validator accepted geometry associated with a non-intersecting cell");

        // Inject a duplicate edge traversal to ensure the validator detects
        // repeated geometry references, even when geometry flags are correct.
        auto& innerEdges = geometry.polylines()[inner].edges;
        innerEdges.push_back(innerEdges.front());
        require(mesh.computeMesh(finalized, geometry, grid), "Duplicate fixture generation failed");
        const auto duplicates = mesh.validateComputeMesh(grid, geometry);
        bool foundDuplicate = false;
        for (const auto& check : duplicates.checks)
            if (check.firstError.find("Duplicate geometry index") != std::string::npos)
                foundDuplicate = true;
        require(!duplicates.passed() && foundDuplicate,
                "Validator did not detect duplicate geometry references");
        innerEdges.pop_back();

        // Regeneration must clear previous pools and mappings.
        mesh.setTargetCellSize(2.0);
        require(mesh.computeMesh(finalized, geometry, grid), "Mesh regeneration failed");
        report = mesh.validateComputeMesh(grid, geometry);
        requireValid(report);
        require(report.summary.nCartesianCells == 144 &&
                report.summary.nComputeCells < 144 &&
                report.summary.nComputeGeoms == 9,
                "Incorrect summary after mesh regeneration");

        mesh.clear();
        require(!mesh.validateComputeMesh(grid, geometry).passed(),
                "Validator accepted cleared mesh storage with a populated grid");
    }
}

int main()
{
    try
    {
        testCompactedMesh();
        std::cout << "ComputeMeshValidationTests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
