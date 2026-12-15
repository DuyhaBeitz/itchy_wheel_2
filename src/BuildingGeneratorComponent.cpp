#include "BuildingGeneratorComponent.hpp"

#include <algorithm>

void BuildingGeneratorComponent::Generate() {
    m_pieces.clear();

    // mt19937 output is used directly so a seed gives the same result on every platform
    std::mt19937 rng(static_cast<uint32_t>(m_seed));
    float top = 0.0f;

    auto add_piece = [&](const std::list<Lil::Assets::Model>& keys) {
        if (keys.empty()) return;

        const auto& key = *std::next(keys.begin(), rng() % keys.size());
        if (!Lil::Assets::ModelExists(key)) return;

        // The pivot is the floor's base; anything below it overlaps the floor underneath
        const BoundingBox bounds = Lil::Assets::ModelBounds(key);
        const Vector3 position = {0.0f, top, 0.0f};
        m_pieces.push_back({key, {position, QuaternionIdentity(), {1.0f, 1.0f, 1.0f}}});
        top += bounds.max.y;
    };

    const int min_floors = std::max(m_min_middle_floors, 0);
    const int max_floors = std::max(m_max_middle_floors, min_floors);
    const int middle_count = min_floors + static_cast<int>(rng() % (max_floors - min_floors + 1));

    add_piece(m_first_floor_keys);
    for (int i = 0; i < middle_count; ++i)
        add_piece(m_middle_floor_keys);
    add_piece(m_roof_keys);
}

void BuildingGeneratorComponent::LayoutUpdate() {
    Generate();
}

Transform BuildingGeneratorComponent::PieceTransform(const Piece& piece) const {
    // CHECK: m_transform is assumed to be this component's world transform from GameObject
    return ApplyLocalTransform(m_transform, piece.local);
}

void BuildingGeneratorComponent::Draw() {
    if (m_pieces.empty()) Generate();

    for (const Piece& piece : m_pieces) {
        const Transform t = PieceTransform(piece);
        Lil::Assets::ModelDraw(piece.model_key, t.translation, t.rotation, t.scale);
    }
}

RayCollision BuildingGeneratorComponent::Raycast(Ray ray) const {
    RayCollision closest = {};

    for (const Piece& piece : m_pieces) {
        const RayCollision hit = Lil::Assets::ModelRaycast(piece.model_key, ray, PieceTransform(piece));
        if (hit.hit && (!closest.hit || hit.distance < closest.distance))
            closest = hit;
    }
    return closest;
}