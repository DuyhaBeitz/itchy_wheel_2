#include "Car.hpp"
#include "CityBuilder.hpp"
#include "ItchyWheelPack.hpp"
#include "LilEngine.hpp"
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <algorithm>

namespace {
Lil::Assets::Model LoadPart(const std::string& path) {
    Lil::Assets::Model key(ItchyWheel::Root + path);
    if (!Lil::Assets::ModelExists(key))
        Lil::Assets::ModelAdd(key, Lil::Assets::AssetPath(key.Key()));
    return key;
}
}

Car::Car() {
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
    auto offset = JPH::Vec3(0, -cfg.half_vehicle_height, 0) - mounted->GetCenterOfMass();
    JPH::RefConst<JPH::Shape> shape = new JPH::OffsetCenterOfMassShape(mounted, offset);
    Lil::Physics().GetBodyInterface().SetShape(m_body_id, shape, false, JPH::EActivation::Activate);
    JPH::BodyLockWrite lock(Lil::Physics().GetSystem()->GetBodyLockInterface(), m_body_id);
    if (lock.Succeeded()) {
        auto mass = shape->GetMassProperties();
        mass.ScaleToMass(cfg.mass);
        auto* motion = lock.GetBody().GetMotionProperties();
        motion->SetMassProperties(motion->GetAllowedDOFs(), mass);
    }
    m_alignedBody = m_body_id;
}

void Car::LayoutUpdate() {
    if (m_loadedModel != m_model) {
        Configure();
        m_update_config = true;
    }
    Vehicle::LayoutUpdate();
    m_mount.scale = m_vehicle_config.chassis_scale;
    if (m_body_id != m_alignedBody && !m_body_id.IsInvalid()) AlignChassis();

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

void Car::Draw() {
    if (!IsVisible()) return;
    Vehicle::Draw();
    const auto t = ApplyLocalTransform(m_transform, m_mount);
    Lil::Assets::ModelDraw(m_vehicle_config.chassis_model, t.translation, t.rotation, t.scale);
    for (const auto& wheel : m_wheels) {
        const auto w = WheelTransform(wheel);
        Lil::Assets::ModelDraw(wheel.key, w.translation, w.rotation, w.scale);
    }
}

RayCollision Car::Raycast(Ray ray) const {
    auto hit = Lil::Assets::ModelRaycast(m_vehicle_config.chassis_model, ray, ApplyLocalTransform(m_transform, m_mount));
    for (const auto& wheel : m_wheels) {
        const auto other = Lil::Assets::ModelRaycast(wheel.key, ray, WheelTransform(wheel));
        if (other.hit && (!hit.hit || other.distance < hit.distance)) hit = other;
    }
    return hit;
}
