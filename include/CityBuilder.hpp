#pragma once

#include "Actor.hpp"
#include "Assets.hpp"
#include "CityLayout.hpp"
#include <memory>

class CityBuilder : public Actor {
public:
    LIL_REFLECTABLE()
    CityBuilder();
    ~CityBuilder() override;

    Lil::Assets::Texture m_map;
    int m_seed = 1;
    bool m_collides = true;
    bool m_rebuild = false;

    void Generate();
    void LayoutUpdate() override;
    void Draw() override;
    void DebugDraw() override;
    RayCollision Raycast(Ray ray) const override;

    // World-space inputs and outputs. Offset is in city units relative to
    // the lane center (+2 from the centerline). Negative moves inward.
    Road::Lane GetLaneAt(Vector3 position, Road::Side side, float offset = 0,
                         Vector3 heading = {}, Vector3 exit = {}) const;
    Vector3 GetDirectionAt(Vector3 position, Road::Side side, float offset = 0,
                           Vector3 heading = {}, Vector3 exit = {}) const;

    template<class Archive> void save(Archive& ar) const {
        LIL_SAVE_BASE(Actor)
        LIL_SER_FIELD(m_map)
        LIL_SER_FIELD(m_seed)
        LIL_SER_FIELD(m_collides)
    }
    template<class Archive> void load(Archive& ar) {
        LIL_LOAD_BASE(Actor)
        LIL_SER_FIELD(m_map)
        LIL_SER_FIELD(m_seed)
        LIL_SER_FIELD(m_collides)
        m_rebuild = true;
    }

private:
    struct Generated;
    std::unique_ptr<Generated> m_city;
    void UpdateInstances(bool mapChanged = false);
};
LIL_REFLECT(CityBuilder, bases<Actor>,
    field(m_map),
    field(m_seed),
    field(m_collides),
    field(m_rebuild)
)
LIL_SER_REGISTER_POLYMORPHIC(CityBuilder)
LIL_DISAMBIGUATE_LOAD_SAVE(CityBuilder)
