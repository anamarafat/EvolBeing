#include "PoolValidation.hpp"
#include "MemoryPool.hpp"
#include "ConnectivityPool.hpp"

#include <array>
#include <cstddef>
#include <stdexcept>

namespace geom
{
    namespace
    {
        // Unlike assert(), these checks also execute in Release builds.
        void require(bool condition, const char* message)
        {
            if (!condition)
                throw std::runtime_error(message);
        }

        template<typename Exception, typename Operation>
        void requireThrows(Operation&& operation, const char* message)
        {
            try
            {
                operation();
            }
            catch (const Exception&)
            {
                return;
            }
            throw std::runtime_error(message);
        }

        void testMemoryLayout()
        {
            using Pool = MemoryPool<int, 4>;
            Pool pool;
            pool.reserve(2);
            require(pool.blockCount() == 0 && pool.activeBlockCount() == 0 &&
                    pool.storageSize() == 0 && pool.storageBytes() == 0,
                    "reserve() allocated logical blocks");
            const PoolIndex a = pool.allocateBlock();
            const PoolIndex b = pool.allocateBlock();

            require(a == 0 && b == 1, "Unexpected block IDs");
            require(Pool::blockCapacity() == 4, "Incorrect block capacity");
            require(pool.blockCount() == 2 && pool.activeBlockCount() == 2,
                    "Incorrect block counts");
            require(pool.storageSize() == 8 && pool.storageBytes() == 8 * sizeof(int),
                    "Incorrect storage size");
            require(pool.getBlock(a) == pool.data() &&
                    pool.getBlock(b) == pool.data() + 4,
                    "Blocks are not contiguous");

            for (std::size_t local = 0; local < 4; ++local)
            {
                const PoolIndex index = Pool::globalIndex(b, local);
                require(index == 4 + local, "Incorrect global index");
                pool.getBlock(b)[local] = static_cast<int>(100 + local);
                const Pool& readOnly = pool;
                require(readOnly.getEntity(index) == static_cast<int>(100 + local),
                        "Block and entity access disagree");
                require(&readOnly.getEntity(index) == readOnly.data() + index &&
                        readOnly.getBlock(b) == readOnly.data() + 4,
                        "Incorrect const storage access");
            }
        }

        void testMemoryGrowth()
        {
            using Pool = MemoryPool<int, 4>;
            Pool pool;
            pool.reserve(1);

            // Keep indices, never pointers, across allocation and growth.
            for (std::size_t block = 0; block < 128; ++block)
            {
                const PoolIndex id = pool.allocateBlock();
                require(id == block, "Unexpected ID during growth");
                for (std::size_t local = 0; local < 4; ++local)
                {
                    const PoolIndex index = Pool::globalIndex(id, local);
                    pool.getEntity(index) = static_cast<int>(index) + 1;
                }
            }

            require(pool.blockCount() == 128 && pool.activeBlockCount() == 128 &&
                    pool.storageSize() == 512, "Incorrect counts after growth");
            for (PoolIndex index = 0; index < 512; ++index)
                require(pool.getEntity(index) == static_cast<int>(index) + 1,
                        "An entity changed during pool growth");
        }

        void testMemoryReleaseAndReuse()
        {
            using Pool = MemoryPool<int, 4>;
            Pool pool;
            const PoolIndex a = pool.allocateBlock();
            const PoolIndex b = pool.allocateBlock();
            const PoolIndex c = pool.allocateBlock();
            const PoolIndex survivingEntity = Pool::globalIndex(b, 1);
            pool.getEntity(survivingEntity) = 123;

            pool.releaseBlock(a);
            pool.releaseBlock(c);
            require(pool.blockCount() == 3 && pool.activeBlockCount() == 1,
                    "Incorrect counts after release");
            requireThrows<std::out_of_range>([&] { pool.getBlock(a); },
                                             "Access to released block accepted");
            requireThrows<std::out_of_range>([&] { pool.getEntity(Pool::globalIndex(c, 0)); },
                                             "Access to released entity accepted");
            requireThrows<std::out_of_range>([&] { pool.releaseBlock(c); },
                                             "Double release accepted");

            const PoolIndex reused1 = pool.allocateBlock();
            const PoolIndex reused2 = pool.allocateBlock();
            require((reused1 == a && reused2 == c) ||
                    (reused1 == c && reused2 == a), "Released IDs were not reused");
            require(pool.blockCount() == 3 && pool.activeBlockCount() == 3,
                    "Reusing blocks increased storage or produced incorrect counts");

            // A reused block need not be zero-initialised; the caller fills it.
            pool.getBlock(reused1)[0] = 456;
            pool.getBlock(reused2)[0] = 789;
            require(pool.getEntity(survivingEntity) == 123,
                    "Reusing blocks corrupted a surviving entity");
        }

        void testMemoryBoundsAndClear()
        {
            using Pool = MemoryPool<int, 4>;
            Pool pool;
            const PoolIndex id = pool.allocateBlock();
            requireThrows<std::out_of_range>([&] { pool.getBlock(INVALID_POOL_INDEX); },
                                             "Invalid block ID accepted");
            requireThrows<std::out_of_range>([&] { pool.getEntity(4); },
                                             "Out-of-bounds entity accepted");
            requireThrows<std::out_of_range>([&] { Pool::globalIndex(id, 4); },
                                             "Out-of-bounds local index accepted");
            requireThrows<std::out_of_range>([&] { Pool::globalIndex(INVALID_POOL_INDEX, 0); },
                                             "Invalid global-index input accepted");
            requireThrows<std::length_error>([&] {
                pool.reserve(static_cast<std::size_t>(INVALID_POOL_INDEX) / 4 + 1);
            }, "Oversized reserve accepted");

            pool.releaseBlock(id);
            pool.clear();
            require(pool.blockCount() == 0 && pool.activeBlockCount() == 0 &&
                    pool.storageSize() == 0 && pool.storageBytes() == 0,
                    "clear() did not reset the pool");
            requireThrows<std::out_of_range>([&] { pool.getBlock(id); },
                                             "Old block accessible after clear");
            require(pool.allocateBlock() == 0 && pool.activeBlockCount() == 1,
                    "Pool could not restart after clear");
        }

        void testMemoryCompaction()
        {
            using Pool = MemoryPool<int, 4>;
            Pool pool;
            for (std::size_t b = 0; b < 3; ++b)
                pool.allocateBlock();

            // 10 actual entities, two padded slots. Keep the even IDs.
            for (PoolIndex k = 0; k < 12; ++k)
                pool.getEntity(k) = static_cast<int>(k);
            const auto keep = [](int value) { return value % 2 == 0; };
            const std::size_t count = pool.compact(10, keep);
            require(count == 5, "Incorrect retained entity count");
            require(pool.blockCount() == 2 && pool.activeBlockCount() == 2 &&
                    pool.storageSize() == 8, "Incorrect block metadata after compaction");

            for (PoolIndex k = 0; k < 5; ++k)
                require(pool.getEntity(k) == static_cast<int>(2 * k),
                        "Compaction did not preserve retained order or values");

            requireThrows<std::out_of_range>([&] { pool.getBlock(2); },
                                             "Truncated block is still accessible");
            require(pool.allocateBlock() == 2 && pool.activeBlockCount() == 3,
                    "Pool could not grow after compaction");

            pool.releaseBlock(2);
            requireThrows<std::logic_error>([&] { pool.compact(count, keep); },
                                             "Compaction accepted a pool with released blocks");
            require(pool.allocateBlock() == 2, "Released block was not reusable");
            requireThrows<std::out_of_range>([&] { pool.compact(13, keep); },
                                             "Compaction accepted an invalid logical count");

            require(pool.compact(count, [](int) { return false; }) == 0 &&
                    pool.blockCount() == 0 && pool.activeBlockCount() == 0 &&
                    pool.storageSize() == 0, "Compaction did not remove all entities");
            require(pool.compact(0, keep) == 0, "Empty compaction failed");
            require(pool.allocateBlock() == 0, "Pool could not restart after compaction");
        }

        template<std::size_t Capacity, std::size_t N>
        void checkConnectivity(const ConnectivityPool<Capacity>& pool,
                               const ConnectivityList& list,
                               const std::array<PoolIndex, N>& expected)
        {
            require(list.count == N, "Incorrect connectivity count");
            for (std::size_t i = 0; i < N; ++i)
                require(pool.getEntityIndex(list, i) == expected[i],
                        "Indexed lookup returned the wrong entity");

            std::size_t visited = 0;
            pool.forEach(list, [&](PoolIndex index) {
                require(visited < N, "forEach visited too many entities");
                require(index == expected[visited], "forEach returned the wrong entity");
                ++visited;
            });
            require(visited == N, "forEach missed entities");
        }

        void testConnectivityEmptyAndBounds()
        {
            ConnectivityPool<3> pool;
            ConnectivityList list;
            pool.reserve(1);
            require(list.firstBlock == INVALID_POOL_INDEX && pool.blockCount() == 0 &&
                    pool.activeBlockCount() == 0 && pool.storageBytes() == 0,
                    "Empty list or reserved pool is not empty");
            checkConnectivity(pool, list, std::array<PoolIndex, 0>{});
            requireThrows<std::out_of_range>([&] { pool.getEntityIndex(list, 0); },
                                             "Empty list allowed indexed access");
            requireThrows<std::invalid_argument>([&] { pool.insert(list, INVALID_POOL_INDEX); },
                                                 "Invalid entity index accepted");
            require(list.firstBlock == INVALID_POOL_INDEX && list.count == 0 &&
                    pool.blockCount() == 0, "Invalid insert changed the list");
            pool.release(list);
            require(list.firstBlock == INVALID_POOL_INDEX && list.count == 0,
                    "Releasing an empty list changed its state");

            pool.insert(list, 5);
            requireThrows<std::out_of_range>([&] { pool.getEntityIndex(list, 1); },
                                             "Out-of-range list access accepted");
            checkConnectivity(pool, list, std::array<PoolIndex, 1>{5});
        }

        void testConnectivityChains()
        {
            using Pool = ConnectivityPool<3>;
            Pool pool;
            ConnectivityList a, b;

            // Interleaved inserts ensure a list can span non-adjacent blocks.
            for (PoolIndex i = 0; i < 7; ++i)
            {
                pool.insert(a, i);
                if (i < 4)
                    pool.insert(b, 100 + i);

                if (i == 2)
                    require(pool.blockCount() == 2, "Exactly full blocks allocated an extra block");
            }

            checkConnectivity(pool, a, std::array<PoolIndex, 7>{0, 1, 2, 3, 4, 5, 6});
            checkConnectivity(pool, b, std::array<PoolIndex, 4>{100, 101, 102, 103});
            require(pool.blockCount() == 5 && pool.activeBlockCount() == 5,
                    "Incorrect number of chained blocks");
            require(pool.storageBytes() == 5 * sizeof(Pool::Block),
                    "Incorrect connectivity storage size");

            // Verify the contiguous data representation and next-block links.
            const auto* blocks = pool.data();
            require(a.firstBlock < pool.blockCount() && b.firstBlock < pool.blockCount(),
                    "Invalid first block");
            const PoolIndex aSecond = blocks[a.firstBlock].nextBlock;
            require(aSecond < pool.blockCount() && aSecond != a.firstBlock &&
                    aSecond != b.firstBlock && aSecond != a.firstBlock + 1,
                    "Expected a non-adjacent second block for list A");
            const PoolIndex aThird = blocks[aSecond].nextBlock;
            require(aThird < pool.blockCount() && aThird != aSecond &&
                    aThird != a.firstBlock && blocks[aThird].nextBlock == INVALID_POOL_INDEX,
                    "Invalid final block link");
        }

        void testConnectivityReleaseAndReuse()
        {
            ConnectivityPool<2> pool;
            ConnectivityList a, b, c;
            for (PoolIndex i = 0; i < 5; ++i)
                pool.insert(a, i);
            pool.insert(b, 42);

            pool.release(a);
            require(a.firstBlock == INVALID_POOL_INDEX && a.count == 0,
                    "Released list was not reset");
            require(pool.activeBlockCount() == 1 && pool.blockCount() == 4,
                    "Not all chained blocks were released");
            checkConnectivity(pool, b, std::array<PoolIndex, 1>{42});

            for (PoolIndex i = 10; i < 15; ++i)
                pool.insert(c, i);
            require(pool.activeBlockCount() == 4 && pool.blockCount() == 4,
                    "Connectivity blocks were not reused");
            checkConnectivity(pool, c, std::array<PoolIndex, 5>{10, 11, 12, 13, 14});
            checkConnectivity(pool, b, std::array<PoolIndex, 1>{42});

            pool.release(c);
            pool.release(b);
            require(pool.activeBlockCount() == 0, "Connectivity blocks leaked");
            pool.clear();
            require(pool.blockCount() == 0 && pool.activeBlockCount() == 0 &&
                    pool.storageBytes() == 0, "Connectivity clear did not reset the pool");
            pool.insert(a, 9);
            checkConnectivity(pool, a, std::array<PoolIndex, 1>{9});
            require(pool.blockCount() == 1 && pool.activeBlockCount() == 1,
                    "Connectivity pool could not restart after clear");
        }

        void testSharedGeometry()
        {
            // Small stand-in for compute geometry: one record per geometry edge.
            struct Edge { double x0; double x1; };
            using EdgePool = MemoryPool<Edge, 2>;
            EdgePool edges;
            const PoolIndex block = edges.allocateBlock();
            const PoolIndex g0 = EdgePool::globalIndex(block, 0);
            const PoolIndex g1 = EdgePool::globalIndex(block, 1);
            edges.getEntity(g0) = {1.0, 2.0};
            edges.getEntity(g1) = {2.0, 3.0};

            ConnectivityPool<1> pool;
            ConnectivityList cellA, cellB;
            pool.insert(cellA, g0);
            pool.insert(cellA, g1);
            pool.insert(cellB, g1); // Same geometry, shared by two cells.
            checkConnectivity(pool, cellA, std::array<PoolIndex, 2>{g0, g1});
            checkConnectivity(pool, cellB, std::array<PoolIndex, 1>{g1});
            require(pool.blockCount() == 3, "Capacity-one connectivity failed");

            edges.getEntity(g1).x1 = 4.0;
            double endpoint = 0.0;
            pool.forEach(cellB, [&](PoolIndex index) {
                endpoint = edges.getEntity(index).x1;
            });
            require(endpoint == 4.0, "Shared geometry lookup failed");
            pool.release(cellA);
            checkConnectivity(pool, cellB, std::array<PoolIndex, 1>{g1});
            require(edges.getEntity(g1).x1 == 4.0 && edges.activeBlockCount() == 1,
                    "Releasing connectivity altered the geometry pool");
        }
    }

    std::vector<PoolTestResult> runPoolUnitTests()
    {
        std::vector<PoolTestResult> results;
        const auto run = [&](const char* name, void (*test)())
        {
            try
            {
                test();
                results.push_back({name, true, {}});
            }
            catch (const std::exception& error)
            {
                results.push_back({name, false, error.what()});
            }
            catch (...)
            {
                results.push_back({name, false, "Unknown exception"});
            }
        };

        run("MemoryPool: allocation and contiguous layout", testMemoryLayout);
        run("MemoryPool: growth and index stability", testMemoryGrowth);
        run("MemoryPool: release and reuse", testMemoryReleaseAndReuse);
        run("MemoryPool: bounds and clear", testMemoryBoundsAndClear);
        run("MemoryPool: stable compaction, metadata and reuse", testMemoryCompaction);
        run("ConnectivityPool: empty list and bounds", testConnectivityEmptyAndBounds);
        run("ConnectivityPool: chained blocks and traversal", testConnectivityChains);
        run("ConnectivityPool: release, reuse and clear", testConnectivityReleaseAndReuse);
        run("ConnectivityPool: shared geometry indices", testSharedGeometry);

        return results;
    }
}
