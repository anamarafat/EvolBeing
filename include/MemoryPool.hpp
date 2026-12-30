#pragma once

#include <vector>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace geom
{

using PoolIndex = std::uint32_t;

inline constexpr PoolIndex INVALID_POOL_INDEX =
    std::numeric_limits<PoolIndex>::max();

template<typename T, std::size_t BlockCapacity>
class MemoryPool
{
    static_assert(BlockCapacity > 0);
    static_assert(std::is_trivially_copyable_v<T>);
    static_assert(std::is_default_constructible_v<T>);

public:

    // Reserve memory without allocating logical blocks
    void reserve(std::size_t nBlocks)
    {
        if (nBlocks > maxBlocks())
            throw std::length_error("Memory pool capacity exceeded");

        data_.reserve(nBlocks * BlockCapacity);
        allocated_.reserve(nBlocks);
        freeBlocks_.reserve(nBlocks);
    }

    // Allocate or reuse a block
    PoolIndex allocateBlock()
    {
        if (!freeBlocks_.empty())
        {
            const PoolIndex blockID = freeBlocks_.back();

            freeBlocks_.pop_back();
            allocated_[blockID] = 1;

            return blockID;
        }

        const std::size_t nBlocks = blockCount();

        if (nBlocks >= maxBlocks())
            throw std::length_error("Memory pool exhausted");

        allocated_.push_back(1);

        try
        {
            data_.resize((nBlocks + 1) * BlockCapacity);
        }
        catch (...)
        {
            allocated_.pop_back();
            throw;
        }

        return static_cast<PoolIndex>(nBlocks);
    }

    // Release an entire block for future reuse
    void releaseBlock(PoolIndex blockID)
    {
        validateBlock(blockID);

        freeBlocks_.push_back(blockID);
        allocated_[blockID] = 0;
    }

    // Access the beginning of a block
    T* getBlock(PoolIndex blockID)
    {
        validateBlock(blockID);

        return data_.data()
             + static_cast<std::size_t>(blockID) * BlockCapacity;
    }

    const T* getBlock(PoolIndex blockID) const
    {
        validateBlock(blockID);

        return data_.data()
             + static_cast<std::size_t>(blockID) * BlockCapacity;
    }

    // Access an entity using its global storage index
    T& getEntity(PoolIndex index)
    {
        validateEntity(index);
        return data_[index];
    }

    const T& getEntity(PoolIndex index) const
    {
        validateEntity(index);
        return data_[index];
    }

    // Convert block and local indices into global index
    static PoolIndex globalIndex(
        PoolIndex blockID,
        std::size_t localIndex)
    {
        if (blockID >= maxBlocks() ||
            localIndex >= BlockCapacity)
        {
            throw std::out_of_range("Invalid pool index");
        }

        return static_cast<PoolIndex>(
            static_cast<std::size_t>(blockID)
            * BlockCapacity + localIndex);
    }

    static constexpr std::size_t blockCapacity() noexcept
    {
        return BlockCapacity;
    }

    std::size_t blockCount() const noexcept
    {
        return data_.size() / BlockCapacity;
    }

    std::size_t activeBlockCount() const noexcept
    {
        return blockCount() - freeBlocks_.size();
    }

    std::size_t storageSize() const noexcept
    {
        return data_.size();
    }

    std::size_t storageBytes() const noexcept
    {
        return data_.size() * sizeof(T);
    }

    // Access contiguous backing storage
    T* data() noexcept
    {
        return data_.data();
    }

    const T* data() const noexcept
    {
        return data_.data();
    }

    void clear() noexcept
    {
        data_.clear();
        freeBlocks_.clear();
        allocated_.clear();
    }

    template<typename Predicate>
    std::size_t compact(std::size_t nEntities, Predicate keep)
    {
        if (nEntities > data_.size())
            throw std::out_of_range("Invalid entity count");

        if (!freeBlocks_.empty())
            throw std::logic_error(
                "Compaction requires a densely allocated pool");

        std::size_t writeIndex = 0;

        for (std::size_t readIndex = 0;
            readIndex < nEntities;
            ++readIndex)
        {
            if (!keep(data_[readIndex]))
                continue;

            if (writeIndex != readIndex)
                data_[writeIndex] = data_[readIndex];

            ++writeIndex;
        }

        const std::size_t nBlocks =
            (writeIndex + BlockCapacity - 1) / BlockCapacity;

        data_.resize(nBlocks * BlockCapacity);

        allocated_.resize(nBlocks);

        return writeIndex;
    }

private:

    static constexpr std::size_t maxBlocks() noexcept
    {
        return static_cast<std::size_t>(INVALID_POOL_INDEX)
             / BlockCapacity;
    }

    void validateBlock(PoolIndex blockID) const
    {
        if (blockID >= blockCount() || !allocated_[blockID])
            throw std::out_of_range("Invalid or released block");
    }

    void validateEntity(PoolIndex index) const
    {
        if (index >= data_.size())
            throw std::out_of_range("Invalid entity index");

        validateBlock(
            static_cast<PoolIndex>(index / BlockCapacity));
    }

    std::vector<T> data_;
    std::vector<PoolIndex> freeBlocks_;
    std::vector<std::uint8_t> allocated_;
};

} // namespace geom