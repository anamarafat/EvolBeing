#pragma once
#include "Geometry2D.hpp"

namespace geom
{
    class ComputeMesh2D
    {

        public:

            /* launch without parameters + no copying and no assignment */
            ComputeMesh2D() = default;
            ComputeMesh2D(const ComputeMesh2D&) = delete;
            ComputeMesh2D& operator=(const ComputeMesh2D&) = delete;


            bool computeMesh(const FinalizedGeometry2D& finalizedGeometry);
            
            // Clear compute mesh data
            void clear() noexcept;


    };

}