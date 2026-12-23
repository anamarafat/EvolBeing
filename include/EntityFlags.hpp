#pragma once

#include <cstdint>

namespace geom
{
    using flagType = std::uint8_t;

    enum EntityFlag : flagType
    {
        FLAG_DEAD     = 0x00,
        FLAG_ACTIVE   = 0x01,
        FLAG_GEOMETRY = 0x02,
        FLAG_SPECIES  = 0x04
    };

    enum GeometryFlag : flagType
    {
        GEOM_UNASSIGNED = 0x00,
        GEOM_WALL       = 0x01,
        GEOM_ENTRANCE   = 0x02,
        GEOM_EXIT       = 0x04,
        GEOM_OBSTACLE   = 0x08,
        GEOM_REGION     = 0x10
    };

    inline void setFlag(flagType& flag, flagType mask) noexcept
    {
        flag |= mask;
    }

    inline void removeFlag(flagType& flag, flagType mask) noexcept
    {
        flag &= static_cast<flagType>(~mask);
    }

    inline bool hasFlag(flagType flag, flagType mask) noexcept
    {
        return (flag & mask) == mask;
    }

    inline bool hasAnyFlag(flagType flag, flagType mask) noexcept
    {
        return (flag & mask) != 0;
    }

    inline void clearFlags(flagType& flag) noexcept
    {
        flag = 0x00;
    }


}