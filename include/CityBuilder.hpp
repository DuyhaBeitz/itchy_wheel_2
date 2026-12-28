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

    // One-shot editor settings. Only the resulting Car actors are saved.
    int m_target_cars = 8;
    int m_traffic_seed = 1;
    float m_car_spacing = 16.f;
    float m_min_cruise_speed = 4.f;
    float m_max_cruise_speed = 9.f;
    int m_overtake_percent = 60;
    bool m_populate_cars = false;

    static void ProcessPopulationRequests();
    int PopulateCars();
    // Runtime view only. Never serialized into the level.
    bool managementView = false;
    Vector3 CameraFocus() const;
    void Generate();
    void StreamFourLanes(float playerZ);
    bool HasFourLanes() const;
    void StreamRoad(float playerZ);
    // Distance along the current strip, measured from its first tile.
    float RoadDistance(Vector3 position) const;
    Vector3 RoadPoint(float distance) const;
    bool IsOneWay() const;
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
    float JunctionSpeed(const uuids::uuid& id, const Road::Lane& lane, float nose,
                        float length, float speed, float desired);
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
    void Build(Image image, unsigned textureId, bool fourLanes = false);
    City::Traffic m_traffic;
    bool m_publishTraffic = false;
    struct Generated;
    std::unique_ptr<Generated> m_city;
    void UpdateCutaways(bool changed);
    void UpdateInstances(bool mapChanged = false);
};
LIL_REFLECT(CityBuilder, bases<Actor>,
    field(m_map),
    field(m_seed),
    field(m_collides),
    field(m_rebuild),
    field(m_target_cars),
    field(m_traffic_seed),
    field(m_car_spacing),
    field(m_min_cruise_speed),
    field(m_max_cruise_speed),
    field(m_overtake_percent),
    field(m_populate_cars)
)
LIL_SER_REGISTER_POLYMORPHIC(CityBuilder)
LIL_DISAMBIGUATE_LOAD_SAVE(CityBuilder)
