#include "CityTraffic.hpp"
#include "CityLayout.hpp"
#include <algorithm>
#include <cmath>
#include <raymath.h>

namespace City {
namespace {
int CellIndex(float coordinate) {
    return static_cast<int>(std::floor(coordinate / TileSize));
}

uint64_t Key(int x, int z) {
    return (uint64_t(uint32_t(x)) << 32) | uint32_t(z);
}
}

void Traffic::Report(const CarState& car) {
    auto& state = pending[car.id];
    state = car;
    state.forward.y = 0;
    state.forward = Vector3Normalize(state.forward);
    if (Vector3LengthSqr(state.forward) == 0) state.forward = {0, 0, 1};
}

void Traffic::Publish() {
    cells.clear();
    current.swap(pending);
    pending.clear();
    for (const auto& [id, car] : current) {
        const float r = std::hypot(car.halfLength, car.halfWidth);
        for (int z = CellIndex(car.position.z-r); z <= CellIndex(car.position.z+r); ++z)
            for (int x = CellIndex(car.position.x-r); x <= CellIndex(car.position.x+r); ++x)
                cells[Key(x,z)].push_back(&car);
    }
}

const CarState* Traffic::InBox(Vector3 center, Vector3 forward, float length, float width,
                               const uuids::uuid& ignore) const {
    forward.y = 0;
    if (length < 0 || width < 0 || Vector3LengthSqr(forward) == 0) return nullptr;
    forward = Vector3Normalize(forward);
    const Vector3 right{-forward.z, 0, forward.x};
    const float rx = std::abs(forward.x)*length + std::abs(right.x)*width;
    const float rz = std::abs(forward.z)*length + std::abs(right.z)*width;
    const CarState* best = nullptr;
    float nearest = length;
    for (int z = CellIndex(center.z-rz); z <= CellIndex(center.z+rz); ++z) {
        for (int x = CellIndex(center.x-rx); x <= CellIndex(center.x+rx); ++x) {
            auto cell = cells.find(Key(x,z));
            if (cell == cells.end()) continue;
            for (const auto* car : cell->second) {
                if (car->id == ignore) continue;
                // Separating axes of both rectangles, including cars crossing at an angle.
                const auto delta = Vector3Subtract(car->position, center);
                const float along = Vector3DotProduct(delta, forward);
                const float across = Vector3DotProduct(delta, right);
                const float c = Vector3DotProduct(car->forward, forward);
                const float s = Vector3DotProduct(car->forward, right);
                const float C = std::abs(c), S = std::abs(s);
                const float extent = C*car->halfLength + S*car->halfWidth;
                if (std::abs(along) > length + extent ||
                    std::abs(across) > width + S*car->halfLength + C*car->halfWidth ||
                    std::abs(along*c + across*s) > car->halfLength + C*length + S*width ||
                    std::abs(across*c - along*s) > car->halfWidth + S*length + C*width) continue;
                const float distance = along - extent;
                if (!best || distance < nearest || (distance == nearest && car->id < best->id)) {
                    best = car;
                    nearest = distance;
                }
            }
        }
    }
    return best;
}

const CarState* Traffic::At(Vector3 position, float radius, const uuids::uuid& ignore) const {
    radius = std::max(0.f, radius);
    const CarState* best = nullptr;
    float nearest = radius * radius;
    for (int z = CellIndex(position.z-radius); z <= CellIndex(position.z+radius); ++z) {
        for (int x = CellIndex(position.x-radius); x <= CellIndex(position.x+radius); ++x) {
            auto cell = cells.find(Key(x,z));
            if (cell == cells.end()) continue;
            for (const auto* car : cell->second) {
                if (car->id == ignore) continue;
                const auto d = Vector3Subtract(position, car->position);
                const float along = std::abs(Vector3DotProduct(d, car->forward));
                const float across = std::abs(d.z * car->forward.x - d.x * car->forward.z);
                const float dx = std::max(0.f, across - car->halfWidth);
                const float dz = std::max(0.f, along - car->halfLength);
                const float distance = dx * dx + dz * dz;
                if (distance < nearest || (distance == nearest && (!best || car->id < best->id))) {
                    nearest = distance;
                    best = car;
                }
            }
        }
    }
    return best;
}
}
