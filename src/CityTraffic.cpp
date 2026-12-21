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
