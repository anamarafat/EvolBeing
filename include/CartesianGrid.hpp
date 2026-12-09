#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace geom
{
    using CellID = std::uint32_t;
    using FaceID = std::uint32_t;
    using NodeID = std::uint32_t;

    struct CellThread;
    struct FaceThread;
    struct NodeThread; 

    struct Face;

    struct Node
    {
        NodeID id = 0;

        // Coordinates
        double x = 0.0;
        double y = 0.0;

        // Region membership
        NodeThread* thread = nullptr;

        // Connectivity
        std::vector<Face*> faces;

        // Bitwise flags
        std::uint32_t flags = 0;
    };

    enum class CellClassification : std::uint8_t { Unclassified, Active, Geometry, Dead };

    struct Cell
    {
        CellID id = 0;
        CellClassification classification = CellClassification::Unclassified;

        // Hierarchy
        CellThread* thread = nullptr;
        Cell* parent = nullptr;
        std::array<Cell*, 4> children{};
        std::uint8_t numChildren = 0;

        // Connectivity
        std::vector<Face*> faces;
        std::vector<Node*> nodes;

        // Bitwise flags
        std::uint32_t flags = 0;
    };

    struct Face
    {
        FaceID id = 0;

        // Adjacent cells
        Cell* owner = nullptr;
        Cell* neighbor = nullptr;

        Node* inode = nullptr;
        Node* jnode = nullptr;

        // Hierarchy
        FaceThread* thread = nullptr;
        Face* parent = nullptr;
        std::array<Face*, 2> children{};
        std::uint8_t numChildren = 0;

        // Bitwise flags
        std::uint32_t flags = 0;
    };

    /* Thread Business */
    enum class RegionType : std::uint8_t
    {
        CartesianMesh,
        RefinedRegion,
        SpecialRegion
    };

    struct CellThread
    {
        std::uint32_t id = 0;
        RegionType type = RegionType::CartesianMesh;

        std::vector<Cell*> cells;
        std::uint32_t flags = 0;
    };

    struct FaceThread
    {
        std::uint32_t id = 0;
        RegionType type = RegionType::CartesianMesh;

        std::vector<Face*> faces;
        std::uint32_t flags = 0;
    };

    struct NodeThread
    {
        std::uint32_t id = 0;
        RegionType type = RegionType::CartesianMesh;

        std::vector<Node*> nodes;
        std::uint32_t flags = 0;
    };

    class CartesianGrid
    {
    public:
        void generate(
            std::uint32_t nx,
            std::uint32_t ny,
            double cellSize,
            double x0 = 0.0,
            double y0 = 0.0
        );

        void clear() noexcept;

        std::uint32_t nx() const { return nx_; }
        std::uint32_t ny() const { return ny_; }
        double cellSize() const { return cellSize_; }
        double x0() const { return x0_; }
        double y0() const { return y0_; }

        // Mesh statistics
        std::size_t cellCount() const { return cells_.size(); }
        std::size_t faceCount() const { return faces_.size(); }
        std::size_t nodeCount() const { return nodes_.size(); }
        std::size_t cellThreadCount() const { return cellThreads_.size(); }
        std::size_t faceThreadCount() const { return faceThreads_.size(); }
        std::size_t nodeThreadCount() const { return nodeThreads_.size(); }
        
        Cell* cellAt(std::uint32_t i, std::uint32_t j) const;
        Face* verticalFaceAt(std::uint32_t i, std::uint32_t j) const;
        Face* horizontalFaceAt(std::uint32_t i, std::uint32_t j) const;
        Node* nodeAt(std::uint32_t i, std::uint32_t j) const;

    private:
        std::vector<std::unique_ptr<Cell>> cells_;
        std::vector<std::unique_ptr<Face>> faces_;
        std::vector<std::unique_ptr<Node>> nodes_;

        // Independent region collections
        std::vector<std::unique_ptr<CellThread>> cellThreads_;
        std::vector<std::unique_ptr<FaceThread>> faceThreads_;
        std::vector<std::unique_ptr<NodeThread>> nodeThreads_;

        std::uint32_t nx_ = 0;
        std::uint32_t ny_ = 0;
        double cellSize_ = 1.0;
        double x0_ = 0.0;
        double y0_ = 0.0;
    };
}