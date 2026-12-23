#include "Car.hpp"
#include "CityBuilder.hpp"
#include "LilEngine.hpp"
#include <algorithm>
#include <cmath>

void Car::SetCity(const CityBuilder& city) {
    m_cityId = city.GetID();
    m_passing = {};
    m_offset = 0;
}

CityBuilder* Car::FindCity() {
    auto& world = Lil::World();
    if (auto* city = dynamic_cast<CityBuilder*>(world.GetActor(m_cityId))) return city;
    for (auto& [id, actor] : world.Actors()) {
        if (auto* city = dynamic_cast<CityBuilder*>(actor.get())) {
            SetCity(*city);
            return city;
        }
    }
    return nullptr;
}

void Car::SimulationUpdate(float dt) {
    if (m_wasDriving && !m_autopilot) {
        mForward = mRight = mBrake = mHandBrake = 0;
        m_passing = {};
        m_offset = 0;
    }
    m_wasDriving = m_autopilot;
    auto& bodies = Lil::Physics().GetBodyInterface();
    const auto position = RlVector3(bodies.GetPosition(m_body_id));
    const auto rotation = RlQuat(bodies.GetRotation(m_body_id));
    auto forward = Vector3RotateByQuaternion({0,0,1}, rotation);
    forward.y = 0;
    forward = Vector3Normalize(forward);
    auto* city = FindCity();
    if (city) {
        const auto center = Vector3Add(position, Vector3Scale(forward, m_center));
        const float speed = bodies.GetLinearVelocity(m_body_id).Length();
        city->RegisterCar({GetID(), center, forward, m_halfLength, m_halfWidth, speed,
                           m_autopilot ? std::max(0.f, m_cruise_speed) : speed});
        if (m_autopilot) Drive(*city, position, forward, speed, dt);
    } else if (m_autopilot) {
        mRight = mForward = 0;
        mBrake = 1;
    }
    Vehicle::SimulationUpdate(dt);
    UpdateTireEffects(dt, city);
}

void Car::Drive(CityBuilder& city, Vector3 position, Vector3 forward, float speed, float dt) {
    const auto side = m_side == Road::Left ? Road::Left : Road::Right;
    auto lane = city.GetLaneAt(position, side, 0, forward);
    mForward = mRight = mHandBrake = 0;
    mBrake = 1;
    if (!lane.valid) {
        m_passing = {};
        m_offset = 0;
        return;
    }

    const float nose = m_halfLength + m_center;
    const float gap = std::max(0.25f, m_clearance);
    const float probe = m_halfWidth + 0.15f;
    const float scan = std::max(gap, m_check_distance);
    const float passOffset = std::clamp(m_pass_offset, -4.f, -2.f);
    const auto right = Vector3CrossProduct(lane.tangent, {0,1,0});
    const auto passingLane = Vector3Add(lane.point, Vector3Scale(right, side == Road::Right ? passOffset : -passOffset));
    auto ahead = [&](Vector3 p, float distance) {
        return Vector3Add(p, Vector3Scale(lane.tangent, distance));
    };
    auto clear = [&](Vector3 p, float start, float end) {
        for (float d = start; d <= end; d += 1)
            if (!city.IsFree(ahead(p,d), probe, GetID())) return false;
        return true;
    };

    if (IsPassing()) {
        const auto* target = city.GetCar(m_passing);
        const float behind = target ? Vector3DotProduct(Vector3Subtract(position, target->position), lane.tangent) : 0;
        if (!target || !m_overtakes || behind > target->halfLength + m_halfLength + gap) {
            if (clear(lane.point, -m_halfLength-gap, nose+gap)) m_passing = {};
        }
    } else if (m_overtakes && m_offset == 0 && city.IsStraight(position)) {
        // Only move out for slower traffic travelling in our direction.
        for (float d = nose; d <= nose + scan; d += 1) {
            const auto* lead = city.GetCarAt(ahead(lane.point,d), probe, GetID());
            if (!lead) continue;
            // Following can equalize measured speeds. Compare unconstrained
            // cruise targets before applying the following-distance controller.
            const float advantage = m_cruise_speed - lead->desiredSpeed;
            if (Vector3DotProduct(lead->forward, lane.tangent) < 0.9f || advantage <= 0) break;
            // Allow for the lead car moving throughout the pass and for traffic
            // approaching at our cruise speed while we are in the opposite lane.
            const float distance = d + 2*lead->halfLength + 2*m_halfLength + gap;
            const float seconds = distance / advantage + 2;
            const float room = m_cruise_speed * seconds;
            if (-passOffset < probe + lead->halfWidth) break;
            // A junction can still carry a straight lane. Verify the actual
            // path and check both side approaches before committing to it.
            bool straight = true;
            for (float s = 0; s <= room; s += City::TileSize/2) {
                const auto p = ahead(lane.point, s);
                if (city.IsStraight(p)) continue;
                const auto through = city.GetLaneAt(p, side, 0, lane.tangent, lane.tangent);
                if (!through.valid || Vector3DotProduct(through.tangent, lane.tangent) < 0.999f ||
                    Vector3DistanceSqr(through.point, p) > 0.01f) {
                    straight = false;
                    break;
                }
                const float half = City::TileSize / 2;
                const auto center = Vector3Add(p, Vector3Scale(right, side == Road::Right ? -half/2 : half/2));
                for (float offset = 1.5f*half; offset <= room + scan; offset += half) {
                    const auto delta = Vector3Scale(right, offset);
                    if (!city.IsFree(Vector3Add(center, delta), half, GetID()) ||
                        !city.IsFree(Vector3Subtract(center, delta), half, GetID())) {
                        straight = false;
                        break;
                    }
                }
                if (!straight) break;
            }
            if (straight && clear(passingLane, -scan, 2*room + scan)) m_passing = lead->id;
            break;
        }
    }

    const float targetOffset = IsPassing() ? passOffset : 0;
    const float step = 3 * std::max(0.f, dt);
    m_offset += std::clamp(targetOffset - m_offset, -step, step);
    lane = city.GetLaneAt(position, side, m_offset, forward);

    // Walk the lane in short steps, so probes follow a bend instead of cutting
    // across the sidewalk. Slow down before a turn or the end of the road.
    float desired = std::max(0.f, m_cruise_speed);
    const float lookahead = std::clamp(1.4f + speed*0.35f, 1.8f, 4.0f);
    auto aim = lane.point;
    auto sample = lane;
    for (float d = 0.5f; d <= nose + scan; d += 0.5f) {
        const auto next = Vector3Add(sample.point, Vector3Scale(sample.tangent, 0.5f));
        sample = city.GetLaneAt(next, side, m_offset, sample.tangent);
        if (!sample.valid || Vector3DotProduct(sample.tangent, lane.tangent) < -0.1f) {
            desired = std::min(desired, std::max(0.f, d - nose - gap));
            break;
        }
        if (d <= lookahead) aim = sample.point;
        if (Vector3DotProduct(sample.tangent, lane.tangent) < 0.92f)
            desired = std::min(desired, 2.6f + std::max(0.f, d-3)*0.6f);
        if (d < nose) continue;
        const auto* other = city.GetCarAt(sample.point, probe, GetID());
        if (!other) continue;
        const float leadSpeed = std::max(0.f, Vector3DotProduct(other->forward, sample.tangent)*other->speed);
        desired = std::min(desired, std::max(0.f, leadSpeed + (d - nose - gap - speed*0.5f)));
        break;
    }

    const auto toAim = Vector3Subtract(aim, position);
    const float turn = std::atan2(Vector3DotProduct(toAim, Vector3CrossProduct(forward, {0,1,0})),
                                  Vector3DotProduct(toAim, forward));
    mRight = std::clamp(1.6f * turn, -1.f, 1.f);
    mForward = std::clamp((desired-speed)*0.45f, 0.f, 1.f);
    mBrake = desired < 0.05f ? 1.f : std::clamp((speed-desired)*0.45f, 0.f, 1.f);
}
