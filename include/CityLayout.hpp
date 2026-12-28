#pragma once

#include "BuildingShape.hpp"
#include <raylib.h>
#include <cstdint>
#include <cstddef>
#include <vector>

namespace Road {
// Preserve serialized Left/Right values. The straight four-lane road adds
// one lane on each side, ordered from the driver's left to right.
enum Side : int { OuterLeft = -1, Left, Right, OuterRight };
inline constexpr int LaneCount = OuterRight - OuterLeft + 1;

struct Lane {
    Vector3 point{};     // Closest point on the requested lane at road height
    Vector3 tangent{};   // Unit travel direction
    bool valid = false;
};
}

namespace City {
inline constexpr float TileSize = 8.0f;
inline constexpr float Surface = 0.5f;

struct Cell {
    int x, z;
    Cell operator+(Cell b) const { return {x + b.x, z + b.z}; }
    Cell operator*(int n) const { return {x * n, z * n}; }
    Vector3 Center() const { return {x * TileSize, 0, z * TileSize}; }
};

// Clockwise from east, with image rows running along +Z.
inline constexpr Cell Steps[] = {{1,0}, {0,1}, {-1,0}, {0,-1}};
enum class Junction { Straight, Bend, Tee, Cross };
struct Tile {
    Junction junction;
    int turns; // clockwise quarter turns from the pack's default orientation
};
struct Lot {
    Cell pivot;
    int turns;
    BuildingShape shape;
};

class Layout {
public:
    explicit Layout(const Image& image);
    int Width() const { return width; }
    int Height() const { return height; }
    bool IsRoad(Cell p) const;
    Tile RoadTile(Cell p) const;
    int EndCap(Cell p) const; // quarter turns for a closed end, or -1
    std::vector<Lot> Buildings() const;
    Road::Lane Sample(Vector3 position, Road::Side side, float offset,
                      Vector3 heading, Vector3 exit) const;

private:
    int width, height;
    std::vector<uint8_t> roads;
    bool Inside(Cell p) const;
    size_t Index(Cell p) const { return static_cast<size_t>(p.z) * width + p.x; }
    int Connections(Cell p) const;
};
}
