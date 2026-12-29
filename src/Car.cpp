#include "Car.hpp"
#include "CityBuilder.hpp"
#include "ItchyWheelPack.hpp"
#include "LilEngine.hpp"
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <algorithm>
#include <cmath>

namespace {
Lil::Assets::Model LoadPart(const std::string& path) {
    Lil::Assets::Model key(ItchyWheel::Root + path);
    if (!Lil::Assets::ModelExists(key))
        Lil::Assets::ModelAdd(key, Lil::Assets::AssetPath(key.Key()));
    return key;
}
}

Car::Car() {
    // One world-space emitter batches all tire contacts for this car.
    m_smoke.m_active = false;
    m_smoke.m_max_particles = 96;
    m_smoke.m_lifetime_min = 0.45f;
    m_smoke.m_lifetime_max = 0.85f;
    m_smoke.m_initial_velocity = {0,0.8f,0};
    m_smoke.m_velocity_random = {0.6f,0.25f,0.6f};
    m_smoke.m_gravity = {};
    m_smoke.m_size_start = 0.35f;
    m_smoke.m_size_end = 1.35f;
    m_smoke.m_size_random = 0.25f;
    m_smoke.m_color_start = {255,255,255,255};
    m_smoke.m_color_end = {255,255,255,100};
    m_smoke.m_rotation_random = 180;
    m_smoke.m_spin_min = -55;
    m_smoke.m_spin_max = 55;

    auto& config = m_vehicle_config;
    config.half_vehicle_height = 0.25f;
    config.FrontSuspensionMinLength = config.RearSuspensionMinLength = 0.08f;
    config.FrontSuspensionMaxLength = config.RearSuspensionMaxLength = 0.24f;
    config.FrontSuspensionFrequency = config.RearSuspensionFrequency = 2.5f;
    config.MaxSteeringAngle = 55 * DEG2RAD;
}

void Car::Configure() {
    m_model = std::clamp(m_model, 0, int(CarModels.count)-1);
    m_loadedModel = m_model;
    const auto& assets = ItchyWheel::Assets();
    const Lil::Assets::Texture smoke(ItchyWheel::Root + "Particles/CarDriftSmoke/DriftSmoke.png");
    if (!Lil::Assets::TextureExists(smoke))
        Lil::Assets::TextureAdd(smoke, Lil::Assets::AssetPath(smoke.Key()));
    m_smoke.SetTexture(smoke);
    auto entry = std::find_if(assets.begin(), assets.end(), [&](const auto& asset) {
        return asset.contains("vehicle") && asset.value("name", "") == CarModels.labels[m_model];
    });
    if (entry == assets.end()) return;

    const auto& spec = entry->at("vehicle");
    auto& config = m_vehicle_config;
    config.chassis_model = LoadPart(spec.at("base"));
    config.chassis_scale = {1,1,1};
    m_wheels.clear();
    for (const auto& mount : spec.at("wheels")) {
        const auto p = mount.at("position").get<std::array<float,3>>();
        const auto q = mount.at("rotation").get<std::array<float,4>>();
        m_wheels.push_back({LoadPart(mount.at("path")), {p[0],p[1],p[2]}, {q[0],q[1],q[2],q[3]}, 0});
    }
    if (m_wheels.size() < 4 || !Lil::Assets::ModelExists(config.chassis_model)) return;

    // Manifest forward is +X, vehicle forward is +Z. Center the axles around
    // the physics origin. Tandem rear hubs share one simulated axle per side.
    std::sort(m_wheels.begin(), m_wheels.end(), [](const Wheel& a, const Wheel& b) {
        return a.hub.x > b.hub.x;
    });
    const float front = m_wheels.front().hub.x;
    float rear = 0;
    for (size_t i = 2; i < m_wheels.size(); ++i) rear += m_wheels[i].hub.x;
    rear /= float(m_wheels.size()-2);
    const auto wheelBounds = Lil::Assets::ModelBounds(m_wheels.front().key);
    config.wheel_radius = (wheelBounds.max.y-wheelBounds.min.y)/2;
    config.wheel_width = wheelBounds.max.z-wheelBounds.min.z;
    config.half_vehicle_width = std::abs(m_wheels.front().hub.z);
    config.half_vehicle_length = (front-rear)/2 + 2*config.wheel_radius;
    const float ride = 0.9f*config.half_vehicle_height +
        (config.FrontSuspensionMinLength + config.FrontSuspensionMaxLength)/2;
    m_mount.rotation = QuaternionFromAxisAngle({0,1,0}, -PI/2);
    m_mount.translation = {0, -ride-m_wheels.front().hub.y, -(front+rear)/2};
    for (auto& wheel : m_wheels) {
        const bool isFront = wheel.hub.x == front;
        wheel.slot = (isFront ? 0 : 2) + (wheel.hub.z > 0 ? 1 : 0);
        wheel.axleOffset = wheel.hub.x - (isFront ? front : rear);
    }
    const auto bounds = Lil::Assets::ModelBounds(config.chassis_model);
    m_halfLength = (bounds.max.x - bounds.min.x)/2;
    m_center = (bounds.max.x + bounds.min.x)/2 + m_mount.translation.z;
    m_halfWidth = std::max({std::abs(bounds.min.z), std::abs(bounds.max.z),
                            config.half_vehicle_width + config.wheel_width/2});
}

void Car::SetupComponents() {
    Configure();
    Vehicle::SetupComponents();
}

void Car::AlignChassis() {
    // VehicleConfig supports scale, but no pivot/axis adjustment. Reuse the
    // engine's cached hull and apply exactly the same mount as the visual.
    const auto& cfg = m_vehicle_config;
    auto hull = Lil::Physics().GenerateModelCollider(cfg.chassis_model, cfg.chassis_scale);
    if (!hull) return;
    JPH::RefConst<JPH::Shape> mounted = new JPH::RotatedTranslatedShape(
        JphVector3(m_mount.translation), JphQuat(m_mount.rotation), hull);
    // Raise the center of mass slightly for body roll without moving the wheel hubs.
    auto offset = JPH::Vec3(0, -cfg.half_vehicle_height + m_massLift, 0) - mounted->GetCenterOfMass();
    JPH::RefConst<JPH::Shape> shape = new JPH::OffsetCenterOfMassShape(mounted, offset);
    Lil::Physics().GetBodyInterface().SetShape(m_body_id, shape, false, JPH::EActivation::Activate);
    JPH::BodyLockWrite lock(Lil::Physics().GetSystem()->GetBodyLockInterface(), m_body_id);
    if (lock.Succeeded()) {
        auto mass = shape->GetMassProperties();
        mass.ScaleToMass(cfg.mass);
        auto* motion = lock.GetBody().GetMotionProperties();
        motion->SetMassProperties(motion->GetAllowedDOFs(), mass);
    }
    // Wrap each new constraint once. Keep the SDK's tire and surface
    // response and read the live multiplier without rebuilding the car.
    if (m_body_id != m_alignedBody) {
        mVehicleConstraint->SetCombineFriction(
            [this, combine = mVehicleConstraint->GetCombineFriction()]
            (JPH::uint wheel, float& longitudinal, float& lateral, const JPH::Body& road,
             const JPH::SubShapeID& shapeID) {
                combine(wheel, longitudinal, lateral, road, shapeID);
                longitudinal *= m_tireFriction;
                lateral *= m_tireFriction;
            });
    }
    m_alignedLift = m_massLift;
    m_alignedBody = m_body_id;
}

void Car::SpawnOnLane(const Road::Lane& lane) {
    SetPosition(Vector3Add(lane.point, {0,0.8f,0}));
    SetRotation(QuaternionFromAxisAngle({0,1,0}, std::atan2(lane.tangent.x, lane.tangent.z)));
    LayoutUpdate();
    if (!m_autopilot || m_body_id.IsInvalid()) return;

    // Match tire speed to the chassis so first contact doesn't brake the car.
    const float speed = std::max(0.f, m_cruise_speed);
    Lil::Physics().GetBodyInterface().SetLinearVelocity(m_body_id, JphVector3(lane.tangent) * speed);
    for (auto* wheel : mVehicleConstraint->GetWheels())
        wheel->SetAngularVelocity(speed / wheel->GetSettings()->mRadius);
}

void Car::LayoutUpdate() {
    if (m_loadedModel != m_model) {
        Configure();
        m_update_config = true;
    }
    Vehicle::LayoutUpdate();
    m_mount.scale = m_vehicle_config.chassis_scale;
    if (!m_body_id.IsInvalid() && (m_body_id != m_alignedBody || m_massLift != m_alignedLift)) AlignChassis();

    for (int i = 0; i < 2; ++i) {
        if (!m_headlights && !m_lights[i].IsValid()) continue;
        Lil::Render::LightDesc lamp;
        lamp.type = Lil::Render::LightType::Spot;
        lamp.enabled = m_headlights;
        lamp.cast_shadows = false;
        lamp.lumen = 15;
        const Vector3 local{(i ? 1 : -1)*m_vehicle_config.half_vehicle_width, 0, m_center+m_halfLength+0.1f};
        lamp.position = Vector3Add(GetPosition(), Vector3RotateByQuaternion(local, GetRotation()));
        lamp.direction = Vector3RotateByQuaternion({0,-0.1f,1}, GetRotation());
        m_lights[i].Sync(lamp);
    }
}

Transform Car::WheelTransform(const Wheel& wheel) const {
    const auto matrix = mVehicleConstraint->GetWheelWorldTransform(wheel.slot, JPH::Vec3::sAxisZ(), JPH::Vec3::sAxisY());
    const auto pairOffset = Vector3RotateByQuaternion({0,0,wheel.axleOffset}, GetRotation());
    return {Vector3Add(RlVector3(matrix.GetTranslation()), pairOffset),
            QuaternionMultiply(RlQuat(matrix.GetRotation().GetQuaternion()), wheel.rotation), {1,1,1}};
}

void Car::UpdateTireEffects(float dt, CityBuilder* city) {
    if (dt <= 0) return;
    if (m_smoke.ParticleCount()) m_smoke.Tick(dt);

    const auto state = GetVehicleState();
    for (auto& wheel : m_wheels) {
        const int i = wheel.slot;
        if (!state.grounded[i] || state.speed <= 2.f) {
            wheel.marking = false;
            wheel.skid = wheel.smokeBudget = 0;
            continue;
        }
        // Match the tire squeal response, keeping each wheel independent.
        const float slip = std::max(state.lon_slid[i], state.lat_slid[i]);
        const float target = std::clamp((slip - 0.2f) / 0.7f, 0.f, 1.f);
        const float rate = target > wheel.skid ? 20.f : 6.f;
        wheel.skid += (target - wheel.skid) * (1.f - std::exp(-dt * rate));
        const float intensity = wheel.skid * wheel.skid;
        if (intensity <= 0.005f) {
            wheel.marking = false;
            wheel.smokeBudget = 0;
            continue;
        }
        const auto* tire = mVehicleConstraint->GetWheels()[i];
        // Cylinder casts can alternate between tread edges. Project the hub
        // onto the contact plane to track the center of the tire instead.
        const auto hub = WheelTransform(wheel).translation;
        const auto normal = RlVector3(tire->GetContactNormal());
        const auto delta = Vector3Subtract(hub, RlVector3(tire->GetContactPosition()));
        const auto contact = Vector3Subtract(hub, Vector3Scale(normal, Vector3DotProduct(delta, normal)));
        // Smoke can start on mild slip. Rubber needs sustained slip at speed.
        // Ramp both ends of a skid instead of stamping a solid stripe.
        const float skidFactor = std::clamp((wheel.skid - 0.30f) / 0.5f, 0.f, 1.f);
        const float speedFactor = std::clamp((state.speed - 2.5f) / 3.5f, 0.f, 1.f);
        const float strength = 0.8f * skidFactor * speedFactor;
        // Acceleration unloads the driven front axle. Keep straight AI
        // launches clean while allowing slides, braking and manual burnouts.
        const bool straightLaunch = m_autopilot && mForward > 0 && mBrake == 0 &&
                                    mHandBrake == 0 && state.lat_slid[i] < 0.2f;
        if (!straightLaunch && strength > 0.04f && city && city->IsRoadContact(tire->GetContactBodyID(), contact)) {
            const float length = Vector3Distance(contact, wheel.lastMark);
            // Accumulate short steps, but never connect a teleport.
            if (wheel.marking && length >= 0.3f && length < City::TileSize / 2)
                city->AddSkidMark(wheel.lastMark, contact, m_vehicle_config.wheel_width, strength);
            if (!wheel.marking || length >= 0.3f) wheel.lastMark = contact;
            wheel.marking = true;
        } else {
            wheel.marking = false;
        }

        wheel.smokeBudget += 18.f * intensity * std::min(dt, 0.1f);
        const int count = int(wheel.smokeBudget);
        if (!count) continue;
        wheel.smokeBudget -= count;
        m_smoke.SetPosition(Vector3Add(contact, {0,0.12f,0}));
        m_smoke.Burst(count);
    }
}

Transform Car::ChassisTransform() const {
    auto body = m_transform;
    body.rotation = QuaternionMultiply(body.rotation, QuaternionFromAxisAngle({0,0,1}, m_visualRoll));
    return ApplyLocalTransform(body, m_mount);
}

void Car::Draw() {
    if (!IsVisible()) return;
    Vehicle::Draw();
    if (m_smoke.ParticleCount()) m_smoke.Draw();
    const auto t = ChassisTransform();
    Lil::Assets::ModelDraw(m_vehicle_config.chassis_model, t.translation, t.rotation, t.scale);
    for (const auto& wheel : m_wheels) {
        const auto w = WheelTransform(wheel);
        Lil::Assets::ModelDraw(wheel.key, w.translation, w.rotation, w.scale);
    }
}

RayCollision Car::Raycast(Ray ray) const {
    auto hit = Lil::Assets::ModelRaycast(m_vehicle_config.chassis_model, ray, ChassisTransform());
    for (const auto& wheel : m_wheels) {
        const auto other = Lil::Assets::ModelRaycast(wheel.key, ray, WheelTransform(wheel));
        if (other.hit && (!hit.hit || other.distance < hit.distance)) hit = other;
    }
    return hit;
}
