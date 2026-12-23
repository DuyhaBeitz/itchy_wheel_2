#pragma once

#include "Actor.hpp"
#include "Assets.hpp"
#include "CityLayout.hpp"
#include "CityTraffic.hpp"
#include <memory>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>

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
    void SimulationUpdate(float dt) override;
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

    // Report once per simulation frame. Query results last until the layout pass.
    void RegisterCar(const City::CarState& car) { m_traffic.Report(car); }
    const City::CarState* GetCarAt(Vector3 position, float radius, const uuids::uuid& ignore = {}) const {
        return m_traffic.At(position, radius, ignore);
    }
    const City::CarState* GetCarInBox(Vector3 center, Vector3 forward, float halfLength,
                                       float halfWidth, const uuids::uuid& ignore = {}) const {
        return m_traffic.InBox(center, forward, halfLength, halfWidth, ignore);
    }
    bool IsFree(Vector3 position, float radius = 1, const uuids::uuid& ignore = {}) const {
        return GetCarAt(position, radius, ignore) == nullptr;
    }
    const City::CarState* GetCar(const uuids::uuid& id) const { return m_traffic.Find(id); }
    size_t CarCount() const { return m_traffic.Count(); }
    bool IsStraight(Vector3 position) const;
    bool IsRoadContact(JPH::BodyID body, Vector3 position) const;
    void AddSkidMark(Vector3 from, Vector3 to, float width, float strength = 1.f);
    size_t SkidMarkCount() const;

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
    City::Traffic m_traffic;
    bool m_publishTraffic = false;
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
