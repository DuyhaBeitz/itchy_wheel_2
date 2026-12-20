#include "CityLayout.hpp"
#include <raymath.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace City {
Layout::Layout(const Image& image) : width(image.width), height(image.height),
    roads(static_cast<size_t>(width) * height) {
    for (int z = 0; z < height; ++z) {
        for (int x = 0; x < width; ++x) {
            const Color pixel = GetImageColor(image, x, z);
            roads[Index({x,z})] = pixel.r == 0 && pixel.g == 0 && pixel.b == 0;
        }
    }
}

bool Layout::Inside(Cell p) const {
    return p.x >= 0 && p.z >= 0 && p.x < width && p.z < height;
}

bool Layout::IsRoad(Cell p) const {
    return Inside(p) && roads[Index(p)];
}

int Layout::Connections(Cell p) const {
    int mask = 0;
    for (int d = 0; d < 4; ++d)
        if (IsRoad(p + Steps[d])) mask |= 1 << d;
    return mask;
}

Tile Layout::RoadTile(Cell p) const {
    const int mask = Connections(p);
    // The pack's bend opens east and south. Its T has the same exits plus west.
    for (int d = 0; d < 4; ++d) {
        const int rotated = ((mask | mask << 4) >> d) & 15;
        if (rotated == 3) return {Junction::Bend, d};
        if (rotated == 7) return {Junction::Tee, d};
    }
    if (mask == 15) return {Junction::Cross, 0};
    return {Junction::Straight, (mask & 10) ? 1 : 0};
}

int Layout::EndCap(Cell p) const {
    const unsigned mask = Connections(p);
    if (!std::has_single_bit(mask)) return -1;
    const int opening = std::countr_zero(mask);
    // Leave roads that lead off the image open for adjoining maps.
    return Inside(p + Steps[(opening+2)%4]) ? (opening+3)%4 : -1;
}

std::vector<Lot> Layout::Buildings() const {
    std::vector<Lot> lots;
    std::vector<uint8_t> taken(roads.size());
    auto free = [&](Cell p) {
        return Inside(p) && !taken[Index(p)];
    };
    // Reserve the continuous sidewalk around roads, including diagonal corners.
    for (int z = 0; z < height; ++z)
        for (int x = 0; x < width; ++x)
            if (IsRoad({x,z}))
                for (int dz = -1; dz <= 1; ++dz)
                    for (int dx = -1; dx <= 1; ++dx) {
                        Cell p{x+dx, z+dz};
                        if (Inside(p)) taken[Index(p)] = true;
                    }

    // Both corner models face +X and -Z. The inverted model extends one
    // cell behind its pivot (+Z) and one to the right of that cell (+X).
    for (int z = 0; z < height; ++z) {
        for (int x = 0; x < width; ++x) {
            Cell p{x,z};
            if (!IsRoad(p)) continue;
            for (int d = 0; d < 4; ++d) {
                const Cell a = Steps[d], b = Steps[(d+1)%4];
                if (!IsRoad(p+a) || !IsRoad(p+b)) continue;
                const Cell inner = p + a*2 + b*2;
                if (free(inner) && IsRoad(p+a*2) && IsRoad(p+b*2)) {
                    lots.push_back({inner, (d+3)%4, BuildingShape::Angle});
                    taken[Index(inner)] = true;
                }
                if (IsRoad(p+a*(-1)) || IsRoad(p+b*(-1))) continue;
                const Cell back = p + a*(-2) + b*(-2);
                if (free(back) && free(back+a) && free(back+b)) {
                    lots.push_back({back+a, (d+1)%4, BuildingShape::AngleInvert});
                    taken[Index(back)] = taken[Index(back+a)] = taken[Index(back+b)] = true;
                }
            }
        }
    }

    for (int z = 0; z < height; ++z) {
        for (int x = 0; x < width; ++x) {
            Cell p{x,z};
            if (!free(p)) continue;
            for (int d = 0; d < 4; ++d) {
                if (!IsRoad(p + Steps[d]*2)) continue;
                lots.push_back({p, d, BuildingShape::Straight});
                break;
            }
        }
    }
    return lots;
}

Road::Lane Layout::Sample(Vector3 position, Road::Side side, float offset,
                          Vector3 heading, Vector3 exit) const {
    constexpr float half = TileSize / 2;
    const Cell cell{static_cast<int>(std::floor(position.x / TileSize + 0.5f)),
                    static_cast<int>(std::floor(position.z / TileSize + 0.5f))};
    if (!IsRoad(cell)) return {};
    int mask = Connections(cell);
    if (!mask) return {};
    // End tiles continue to their outer edge, including at the edge of the PNG.
    if (std::has_single_bit(static_cast<unsigned>(mask)))
        mask |= ((mask << 2) | (mask >> 2)) & 15;

    const float sign = side == Road::Right ? 1.0f : -1.0f;
    const float lateral = sign *
        std::clamp(half * 0.5f + offset, -half + 0.25f, half - 0.25f);
    const Vector3 center = Vector3Add(cell.Center(), {0, Surface, 0});
    position.y = Surface;
    heading.y = exit.y = 0;
    heading = Vector3Normalize(heading);
    exit = Vector3Normalize(exit);

    Road::Lane best;
    float bestCost = std::numeric_limits<float>::infinity();
    for (int i = 0; i < 4; ++i) {
        if (!(mask & (1 << i))) continue;
        const Vector3 in = Vector3Scale(Steps[i].Center(), -1 / TileSize);
        for (int j = 0; j < 4; ++j) {
            if (i == j || !(mask & (1 << j))) continue;
            const Vector3 out = Vector3Scale(Steps[j].Center(), 1 / TileSize);
            const bool straight = (i+2)%4 == j;
            Vector3 point, tangent;
            if (straight) {
                tangent = in;
                point = Vector3Add(center, Vector3Scale(in, Vector3DotProduct(Vector3Subtract(position, center), in)));
            } else {
                // A quarter circle meets both adjacent straight lanes tangentially.
                const auto corner = Vector3Add(center, Vector3Scale(Vector3Subtract(out, in), half));
                auto radial = Vector3Subtract(position, corner);
                if (Vector3LengthSqr(radial) < 1e-8f) radial = Vector3Subtract(in, out);
                radial = Vector3Normalize(radial);
                point = Vector3Add(corner, Vector3Scale(radial, half));
                tangent = Vector3Add(Vector3Scale(in, -Vector3DotProduct(radial, out)),
                                     Vector3Scale(out, Vector3DotProduct(radial, in)));
            }
            const auto right = Vector3CrossProduct(tangent, {0,1,0});
            // Select travel direction using the normal lane even when the
            // requested offset is on or across the centerline.
            const auto nominal = Vector3Add(point, Vector3Scale(right, sign * half / 2));
            // Favor the lane under the car, continuing straight at a junction
            // unless the driver requests a specific outgoing branch.
            const float cost = Vector3DistanceSqr(position, nominal)
                - TileSize * TileSize * (0.5f * Vector3DotProduct(heading, tangent) + Vector3DotProduct(exit, out))
                + (straight ? 0 : 1);
            if (cost < bestCost) {
                bestCost = cost;
                best = {Vector3Add(point, Vector3Scale(right, lateral)), tangent, true};
            }
        }
    }
    return best;
}
}
