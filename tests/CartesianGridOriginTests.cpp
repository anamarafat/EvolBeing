#include "CartesianGrid.hpp"
#include <cassert>
#include <stdexcept>

int main()
{
    geom::CartesianGrid grid;
    grid.generate(3, 2, 0.5, -4.0, 7.0);
    assert(grid.nx() == 3 && grid.ny() == 2);
    assert(grid.x0() == -4.0 && grid.y0() == 7.0);
    assert(grid.cellSize() == 0.5);
    assert(grid.nodeAt(0, 0)->x == -4.0);
    assert(grid.nodeAt(3, 2)->y == 8.0);
    assert(grid.cellAt(2, 1)->nodes[0] == grid.nodeAt(2, 1));
    assert(grid.verticalFaceAt(2, 1)->inode == grid.nodeAt(2, 1));
    assert(grid.horizontalFaceAt(2, 1)->jnode == grid.nodeAt(3, 1));
    assert(grid.cellAt(3, 1) == nullptr);
    grid.generate(2, 3, 2.0, 10.0, -5.0);
    assert(grid.cellCount() == 6);
    assert(grid.nodeAt(2, 3)->x == 14.0);
    assert(grid.nodeAt(2, 3)->y == 1.0);
    grid.generate(1, 1, 1.0);
    assert(grid.x0() == 0.0 && grid.y0() == 0.0);
    grid.clear();
    assert(grid.nodeAt(0, 0) == nullptr);
    assert(grid.cellAt(0, 0) == nullptr);
}
