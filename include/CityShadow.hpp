#pragma once

#include <raymath.h>
#include <cmath>

namespace City {
// Conservative bounds for the Basic backend's directional shadow map.
// Include all heights: even a roof behind the camera can shade a visible road.
struct ShadowBox {
    Vector3 center, right, up, direction;
    float range;

    static ShadowBox Directional(Vector3 eye, Vector3 forward, Vector3 direction, float range) {
        direction = Vector3Normalize(direction);
        const Vector3 axis = std::abs(direction.y) > 0.99f ? Vector3{0,0,1} : Vector3{0,1,0};
        const auto right = Vector3Normalize(Vector3CrossProduct(direction, axis));
        return {Vector3Add(eye, Vector3Scale(forward, range * 0.5f)), right,
                Vector3CrossProduct(right, direction), direction, range};
    }

    bool Intersects(Vector3 point, float radius) const {
        const auto d = Vector3Subtract(point, center);
        // Leave room for the renderer's texel snapping at the volume edges.
        const float extent = range + radius + range / 64.f;
        return std::abs(Vector3DotProduct(d, right)) <= extent &&
               std::abs(Vector3DotProduct(d, up)) <= extent &&
               std::abs(Vector3DotProduct(d, direction)) <= extent;
    }
};
}
