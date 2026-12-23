#pragma once

#include <raylib.h>
#include <stduuid/uuid.h>
#include <unordered_map>
#include <vector>

namespace City {
struct CarState {
    uuids::uuid id;
    Vector3 position; // center of the footprint
    Vector3 forward;
    float halfLength;
    float halfWidth;
    float speed = 0;
    float desiredSpeed = speed; // Manual vehicles default to their measured speed.
    uuids::uuid passing{};
};

// Reports never change the snapshot that drivers are currently reading.
class Traffic {
public:
    Traffic() = default;
    Traffic(const Traffic&) = delete;
    Traffic& operator=(const Traffic&) = delete;

    void Report(const CarState& car);
    void Publish();
    const CarState* At(Vector3 position, float radius, const uuids::uuid& ignore = {}) const;
    // Nearest footprint along an oriented corridor in the XZ plane.
    const CarState* InBox(Vector3 center, Vector3 forward, float halfLength, float halfWidth,
                          const uuids::uuid& ignore = {}) const;
    const CarState* Find(const uuids::uuid& id) const {
        auto it = current.find(id);
        return it == current.end() ? nullptr : &it->second;
    }
    size_t Count() const { return current.size(); }

private:
    std::unordered_map<uuids::uuid, CarState> pending, current;
    std::unordered_map<uint64_t, std::vector<const CarState*>> cells;
};
}
