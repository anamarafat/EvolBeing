#pragma once

#include "MemoryPool.hpp"

#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace geom
{

    struct ConnectivityList
    {
        PoolIndex firstBlock = INVALID_POOL_INDEX;
        std::uint32_t count = 0;
    };


    template<std::size_t Capacity>
    struct ConnectivityBlock
    {
        PoolIndex indices[Capacity]{};
        PoolIndex nextBlock = INVALID_POOL_INDEX;
    };


    template<std::size_t Capacity>
    class ConnectivityPool
    {
        static_assert(Capacity > 0);

    public:

        using Block = ConnectivityBlock<Capacity>;

        // Reserve memory for connectivity blocks
        void reserve(std::size_t nBlocks)
        {
            pool_.reserve(nBlocks);
        }


        // Insert an entity index into a connectivity list
        void insert(ConnectivityList& list, PoolIndex entityIndex)
        {
            if (entityIndex == INVALID_POOL_INDEX)
                throw std::invalid_argument("Invalid entity index");

            if (list.count == std::numeric_limits<std::uint32_t>::max())
                throw std::length_error("Connectivity count exceeded");

            // Allocate the first block if the list is empty
            if (list.count == 0)
            {
                list.firstBlock = allocateBlock();
            }

            // Find the last block
            PoolIndex blockID = list.firstBlock;

            while (pool_.getBlock(blockID)->nextBlock
                != INVALID_POOL_INDEX)
            {
                blockID = pool_.getBlock(blockID)->nextBlock;
            }

            // Determine the local insertion index
            const std::size_t localIndex = list.count % Capacity;

            // Allocate another block if the last block is full
            if (list.count > 0 && localIndex == 0)
            {
                const PoolIndex newBlockID = allocateBlock();

                pool_.getBlock(blockID)->nextBlock = newBlockID;

                blockID = newBlockID;
            }

            // Insert the entity index
            pool_.getBlock(blockID)->indices[localIndex] = entityIndex;

            ++list.count;
        }


        // Retrieve an individual entity index
        PoolIndex getEntityIndex(const ConnectivityList& list,
            std::size_t index) const
        {
            if (index >= list.count)
                throw std::out_of_range("Invalid connectivity index");

            PoolIndex blockID = list.firstBlock;

            const std::size_t blockOffset = index / Capacity;
            const std::size_t localIndex  = index % Capacity;

            for (std::size_t i = 0; i < blockOffset; ++i)
            {
                blockID = pool_.getBlock(blockID)->nextBlock;
            }

            return pool_.getBlock(blockID)->indices[localIndex];
        }


        // Traverse all associated entity indices
        template<typename Visitor>
        void forEach(
            const ConnectivityList& list,
            Visitor&& visitor) const
        {
            PoolIndex blockID = list.firstBlock;
            std::size_t remaining = list.count;

            while (remaining > 0)
            {
                const Block* block = pool_.getBlock(blockID);

                const std::size_t nItems =
                    std::min(remaining, Capacity);

                for (std::size_t i = 0; i < nItems; ++i)
                {
                    visitor(block->indices[i]);
                }

                remaining -= nItems;

                blockID = block->nextBlock;
            }
        }


        // Release all blocks belonging to a connectivity list
        void release(ConnectivityList& list)
        {
            PoolIndex blockID = list.firstBlock;

            while (blockID != INVALID_POOL_INDEX)
            {
                const PoolIndex nextBlockID =
                    pool_.getBlock(blockID)->nextBlock;

                pool_.releaseBlock(blockID);

                blockID = nextBlockID;
            }

            list.firstBlock = INVALID_POOL_INDEX;
            list.count = 0;
        }


        // Total number of blocks
        std::size_t blockCount() const noexcept
        {
            return pool_.blockCount();
        }


        // Number of currently allocated blocks
        std::size_t activeBlockCount() const noexcept
        {
            return pool_.activeBlockCount();
        }


        // Checked, read-only access for validating connectivity chains.
        const Block* getBlock(PoolIndex blockID) const
        {
            return pool_.getBlock(blockID);
        }

        // Access contiguous storage for GPU transfer
        const Block* data() const noexcept
        {
            return pool_.data();
        }


        std::size_t storageBytes() const noexcept
        {
            return pool_.storageBytes();
        }


        // Clear the entire connectivity pool
        void clear() noexcept
        {
            pool_.clear();
        }


    private:

        // Allocate and initialise a connectivity block
        PoolIndex allocateBlock()
        {
            const PoolIndex blockID = pool_.allocateBlock();

            pool_.getBlock(blockID)->nextBlock = INVALID_POOL_INDEX;

            return blockID;
        }


        MemoryPool<Block, 1> pool_;
    };

} 