#pragma once

#include "Vehicle.hpp"
#include <optional>
#include "Components/TextureParticleEmitterComponent.hpp"
#include "CityLayout.hpp"
#include "Render/Light.hpp"

class CityBuilder;

inline constexpr EnumAttribute CarModels{
    {"Sedan_01", 0}, {"Sedan_02", 1}, {"Taxi", 2}, {"Neon_drift_01", 3},
    {"Van_01", 4}, {"Police_sedan_01", 5}, {"Truck_01", 6},
    {"CarCarrierTruck_01", 7}, {"Lorry_01", 8}, {"Wreckler_01", 9}
};

class Car : public Vehicle {
public:
    LIL_REFLECTABLE()

    int m_model = 0;
    struct Controls {
        Road::Side lane = Road::Right;
        float throttle = 0, brake = 0;
        float offset = 0; // Relative to lane center during a pass.
    };
    std::optional<Controls> input;
    bool m_autopilot = true;
    bool m_overtakes = false;
    int m_overtakeRoll = 0;
    int m_side = Road::Right;
    float m_cruise_speed = 5.0f;
    float m_check_distance = 10.0f;
    float m_clearance = 2.0f;
    float m_pass_offset = -3.0f;
    // Runtime tuning. Authored cars keep the original physics defaults.
    float m_squeeze = 0.5f; // Fraction of optional passing space to give up.
    float m_tireFriction = 1.f;
    float m_massLift = 0.10f;
    float m_throttleScale = 1.f, m_brakeScale = 1.f;
    bool m_headlights = false;

    Car();
    void SetupComponents() override;
    void LayoutUpdate() override;
    void SimulationUpdate(float dt) override;
    Transform ChassisTransform() const;
    void Draw() override;
    RayCollision Raycast(Ray ray) const override;

    void SpawnOnLane(const Road::Lane& lane);
    void SetCity(const CityBuilder& city);
    bool IsPassing() const { return !m_passing.is_nil(); }

    template<class Archive> static void Settings(Archive& ar, auto& car) {
        LIL_SER_FIELD_OBJECT(car, m_model)
        LIL_SER_FIELD_OBJECT(car, m_autopilot)
        LIL_SER_FIELD_OBJECT(car, m_overtakes)
        LIL_SER_FIELD_OBJECT(car, m_side)
        LIL_SER_FIELD_OBJECT(car, m_cruise_speed)
        LIL_SER_FIELD_OBJECT(car, m_check_distance)
        LIL_SER_FIELD_OBJECT(car, m_clearance)
        LIL_SER_FIELD_OBJECT(car, m_pass_offset)
        LIL_SER_FIELD_OBJECT(car, m_headlights)
        LIL_SER_FIELD_OBJECT(car, m_cityId)
    }
    template<class Archive> void save(Archive& ar) const {
        LIL_SAVE_BASE(Vehicle)
        Settings(ar, *this);
    }
    template<class Archive> void load(Archive& ar) {
        LIL_LOAD_BASE(Vehicle)
        Settings(ar, *this);
        Configure();
        m_update_config = true;
    }

private:
    struct Wheel {
        Lil::Assets::Model key;
        Vector3 hub;
        Quaternion rotation;
        int slot;
        float axleOffset = 0;
        float skid = 0;
        float smokeBudget = 0;
        Vector3 lastMark{};
        bool marking = false;
    };

    int m_loadedModel = -1;
    std::vector<Wheel> m_wheels;
    Transform m_mount = TRANSFORM_EMPTY;
    JPH::BodyID m_alignedBody;
    float m_alignedLift = 0;
    float m_halfLength = 0, m_halfWidth = 0, m_center = 0;
    uuids::uuid m_cityId{}, m_passing{};
    bool m_wasDriving = false;
    Vector3 m_travel{};
    float m_offset = 0;
    float m_visualRoll = 0;
    Lil::Render::Light m_lights[2];

    TextureParticleEmitterComponent m_smoke;
    void UpdateTireEffects(float dt, CityBuilder* city);
    void Configure();
    void AlignChassis();
    Transform WheelTransform(const Wheel& wheel) const;
    CityBuilder* FindCity();
    void Drive(const CityBuilder& city, Vector3 position, Vector3 forward, float speed, Controls controls);
    Controls Autopilot(CityBuilder& city, Vector3 position, Vector3 forward, float speed, float dt);
};

LIL_REFLECT(Car, bases<Vehicle>,
    field(m_model, CarModels),
    field(m_autopilot),
    field(m_overtakes),
    field(m_side, EnumAttribute{{"Left", Road::Left}, {"Right", Road::Right}}),
    field(m_cruise_speed),
    field(m_check_distance),
    field(m_clearance),
    field(m_pass_offset),
    field(m_headlights)
)
LIL_SER_REGISTER_POLYMORPHIC(Car)
LIL_DISAMBIGUATE_LOAD_SAVE(Car)
