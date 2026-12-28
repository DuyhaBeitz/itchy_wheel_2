#include "Car.hpp"
#include "CityBuilder.hpp"
#include "LilEngine.hpp"
#include <algorithm>
#include <cmath>

// A collision or a late turn can put the chassis outside the road tiles.
// Aim back onto the route without moving the body or taking over the pedals.
static Road::Lane DrivingLane(const CityBuilder& city, Vector3 position, Road::Side side,
                              float offset, Vector3 travel) {
    auto lane = city.GetLaneAt(position, side, offset, travel);
    if (!lane.valid && city.IsOneWay())
        lane = city.GetLaneAt(city.RoadPoint(city.RoadDistance(position)), side, offset);
    return lane;
}

void Car::SetCity(const CityBuilder& city) {
    m_cityId = city.GetID();
    m_travel = {};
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
                           m_autopilot ? std::max(0.f, m_cruise_speed) : speed, m_passing});
        if (m_autopilot || input) {
            // Only the initial heading comes from the chassis. Thereafter follow
            // the assigned route, including while sliding or facing backwards.
            if (Vector3LengthSqr(m_travel) == 0) m_travel = forward;
            const auto controls = m_autopilot ? Autopilot(*city, position, m_travel, speed, dt) : *input;
            Drive(*city, position, forward, speed, controls);
        }
    } else if (m_autopilot || input) {
        mRight = mForward = 0;
        mBrake = 1;
    }
    Vehicle::SimulationUpdate(dt);
    // Give slow turns a readable outward lean even when the suspension
    // hardly compresses. Fade it out at rest and keep wheel physics unchanged.
    const auto velocity = RlVector3(bodies.GetLinearVelocity(m_body_id));
    const float speedAlongCar = Vector3DotProduct(velocity, forward);
    const float yawRate = bodies.GetAngularVelocity(m_body_id).GetY();
    const float moving = std::clamp(speedAlongCar / 2.f, -1.f, 1.f);
    const float target = 5.f * DEG2RAD * std::tanh(4.f * yawRate * moving);
    m_visualRoll += (target - m_visualRoll) * (1 - std::exp(-7.f * dt));
    UpdateTireEffects(dt, city);
}

Car::Controls Car::Autopilot(CityBuilder& city, Vector3 position, Vector3 forward, float speed, float dt) {
    const bool wide = city.HasFourLanes();
    auto side = wide ? Road::Side(m_side) : (m_side == Road::Left ? Road::Left : Road::Right);
    auto lane = DrivingLane(city, position, side, 0, forward);
    if (!lane.valid) {
        m_passing = {};
        m_offset = 0;
        return {side, 0, 1};
    }

    const float nose = m_halfLength + m_center;
    const float followGap = std::max(0.25f, m_clearance);
    const float caution = 1 - std::clamp(m_squeeze, 0.f, 1.f);
    constexpr float safetyGap = 1.f;
    const float mergeGap = safetyGap + 2 * caution;
    const float probe = m_halfWidth + 0.15f;
    const float scan = std::max(safetyGap, m_check_distance);
    const bool oneWay = city.IsOneWay();
    float passOffset = oneWay ? -4.f : std::clamp(m_pass_offset, -4.f, -2.f);
    const auto right = Vector3CrossProduct(lane.tangent, {0,1,0});
    // On the wide road offsets are signed along the driver's right vector.
    // Continue in the chosen direction until the chassis reaches that lane.
    if (wide && (side == Road::OuterLeft || m_offset > 0)) passOffset = 4.f;
    auto adjacent = [&](float offset) {
        return Vector3Add(lane.point, Vector3Scale(right, wide || side == Road::Right ? offset : -offset));
    };
    auto passingLane = adjacent(passOffset);
    auto ahead = [&](Vector3 p, float distance) {
        return Vector3Add(p, Vector3Scale(lane.tangent, distance));
    };
    auto box = [&](Vector3 laneCenter, float start, float end) {
        return city.GetCarInBox(ahead(laneCenter, (start + end)*0.5f), lane.tangent,
                                (end - start)*0.5f, probe, GetID());
    };

    // A car being passed holds its lane and leaves room for the merge.
    const auto* alongside = box(passingLane, -m_halfLength-mergeGap, nose+mergeGap);
    bool yielding = alongside && alongside->passing == GetID();
    const bool middle = wide && (side == Road::Left || side == Road::Right);
    if (middle && !yielding) {
        const auto* other = box(adjacent(-passOffset), -m_halfLength-mergeGap, nose+mergeGap);
        yielding = other && other->passing == GetID();
    }
    if (IsPassing() && !oneWay) {
        const auto* target = city.GetCar(m_passing);
        const float behind = target ? Vector3DotProduct(Vector3Subtract(position, target->position), lane.tangent) : 0;
        // The opposite lane can fill after commitment, particularly from
        // side streets. Drop back while we can still return behind the lead.
        const auto* incoming = box(passingLane, 0, std::max(scan, speed * 3 + 12));
        const bool conflict = incoming && Vector3DotProduct(incoming->forward, lane.tangent) < -0.5f;
        if (!target || !m_overtakes || conflict || behind > target->halfLength + m_halfLength + mergeGap) {
            if (!box(lane.point, -m_halfLength-mergeGap, nose+mergeGap)) m_passing = {};
        }
    } else if (!IsPassing() && !yielding && m_overtakes && m_offset == 0 && city.IsStraight(position)) {
        // Look farther ahead at speed so the lane change starts before braking.
        const float front = nose + std::max(scan, std::max(speed, m_cruise_speed) * 1.65f);
        const auto* lead = box(lane.point, 0, front);
        auto canPass = [&]() {
            if (!lead || !lead->passing.is_nil()) return false;
            const float separation = Vector3DotProduct(Vector3Subtract(lead->position, position), lane.tangent);
            if (separation <= 0) return false;
            if (Vector3DotProduct(lead->forward, lane.tangent) < 0.9f) return false;
            if (oneWay) {
                // Only the lane change needs clear road. Look through a tight
                // queue for its pace setter, even behind an equally fast car.
                const auto* blocker = lead;
                while (blocker->desiredSpeed >= m_cruise_speed) {
                    const float tail = Vector3DotProduct(Vector3Subtract(blocker->position, position), lane.tangent)
                                       + blocker->halfLength + 0.5f;
                    if (tail >= front + scan) return false;
                    const auto* next = box(lane.point, tail, std::min(front + scan, tail + scan));
                    if (!next || next == blocker || !next->passing.is_nil() ||
                        Vector3DotProduct(next->forward, lane.tangent) < 0.9f) return false;
                    blocker = next;
                }
                const float margin = caution * scan;
                const float rear = m_halfLength - m_center + safetyGap + margin;
                // Don't trade lanes for a shorter queue with less free road.
                const float room = std::max(separation, nose + safetyGap + std::max(scan, speed * 1.25f)) + margin;
                if (!city.IsStraight(ahead(lane.point, room)) ||
                    box(passingLane, -rear, room)) return false;
                // Probe backwards to find the nearest follower. At the 32 m/s
                // tuning limit it can close up to 48 m in 1.5 seconds.
                const auto* closing = city.GetCarInBox(ahead(passingLane, -rear - 24),
                                                       Vector3Negate(lane.tangent), 24, probe, GetID());
                return !closing || Vector3DotProduct(Vector3Subtract(position, closing->position), lane.tangent)
                    > rear + closing->halfLength + std::max(0.f, closing->speed - speed) * 1.5f;
            }
            // Following can equalize measured speeds. Compare unconstrained
            // cruise targets before applying the following-distance controller.
            const float advantage = m_cruise_speed - lead->desiredSpeed;
            if (advantage <= 0) return false;
            // Allow for the lead car moving throughout the pass and for traffic
            // approaching at our cruise speed while we are in the opposite lane.
            const float distance = separation + lead->halfLength + m_halfLength + mergeGap;
            const float seconds = distance / advantage + 1.25f;
            const float room = m_cruise_speed * seconds;
            if (-passOffset < probe + lead->halfWidth) return false;
            // Check the passing side now and the opposite side when merging back.
            if (box(passingLane, -scan, front)) return false;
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
            if (!straight) return false;
            // Reject a boxed-in lead. Reserve space for our whole car and
            // both gaps ahead of it, including its travel during the pass.
            const float tail = separation + lead->halfLength + 0.5f;
            if (box(lane.point, tail, tail + 2*(m_halfLength + mergeGap) + lead->speed * seconds))
                return false;
            return !box(passingLane, front, 2*room + scan);
        };
        if (canPass()) {
            m_passing = lead->id;
        } else if (middle && lead) {
            passOffset = -passOffset;
            passingLane = adjacent(passOffset);
            if (canPass()) m_passing = lead->id;
        }
    }

    const float targetOffset = IsPassing() ? passOffset : 0;
    const float step = (IsPassing() ? 3.5f : 2.8f) * std::max(0.f, dt);
    m_offset += std::clamp(targetOffset - m_offset, -step, step);
    lane = DrivingLane(city, position, side, m_offset, forward);

    // Walk the lane in short steps, so probes follow a bend instead of cutting
    // across the sidewalk. Slow down before a turn or the end of the road.
    float desired = city.JunctionSpeed(GetID(), lane, nose, 2*m_halfLength, speed,
                                       std::max(0.f, m_cruise_speed));
    if (yielding) desired *= 0.65f;
    auto sample = lane;
    const float horizon = std::max(scan, speed * 1.5f + std::max(6.f, followGap));
    for (float d = 0.5f; d <= nose + horizon; d += 0.5f) {
        const auto next = Vector3Add(sample.point, Vector3Scale(sample.tangent, 0.5f));
        sample = city.GetLaneAt(next, side, m_offset, sample.tangent);
        if (!sample.valid || Vector3DotProduct(sample.tangent, lane.tangent) < -0.1f) {
            desired = std::min(desired, std::max(0.f, d - nose - safetyGap));
            break;
        }
        if (Vector3DotProduct(sample.tangent, lane.tangent) < 0.92f)
            desired = std::min(desired, 2.6f + std::max(0.f, d-3)*0.6f);
        if (d < nose) continue;
        const auto* other = city.GetCarAt(sample.point, probe, GetID());
        if (!other) continue;
        const float leadSpeed = std::max(0.f, Vector3DotProduct(other->forward, sample.tangent)*other->speed);
        const float distance = d - nose;
        // During the lane change, brake for imminent contact with the target
        // even at maximum squeeze. Otherwise keep accelerating past it.
        if (IsPassing() && other->id == m_passing &&
            distance > safetyGap + std::max(0.f, speed - leadSpeed) * 0.55f) continue;
        // Stop early for a late oncoming pass so the passing driver still
        // has room to pull ahead of its target and return to its own lane.
        if (!other->passing.is_nil() && Vector3DotProduct(other->forward, sample.tangent) < -0.5f) {
            desired = std::min(desired, std::max(0.f, distance - safetyGap - 7.f));
            break;
        }
        // A long following gap must not hold a willing driver outside
        // passing range while approaching slower traffic on a straight.
        const bool approaching = m_overtakes && !yielding && city.IsStraight(position)
            && other->desiredSpeed < m_cruise_speed && Vector3DotProduct(other->forward, sample.tangent) > 0.9f;
        const float gap = IsPassing() || approaching ? safetyGap : followGap;
        desired = std::min(desired, std::max(0.f, leadSpeed + distance - gap - speed*0.5f));
        break;
    }

    // Keep the new lane even after clearing the entire queue. Switch the
    // lane reference only once the chassis has followed the steering target.
    if (oneWay && IsPassing() && m_offset == passOffset &&
        std::abs(Vector3DotProduct(Vector3Subtract(position, passingLane), right)) < 0.6f) {
        side = wide ? Road::Side(side + (passOffset > 0 ? 1 : -1))
                    : (side == Road::Right ? Road::Left : Road::Right);
        m_side = side;
        m_passing = {};
        m_offset = 0;
    }
    return {side, std::clamp((desired-speed)*0.45f, 0.f, 1.f),
            desired < 0.05f ? 1.f : std::clamp((speed-desired)*0.45f, 0.f, 1.f), m_offset};
}

void Car::Drive(const CityBuilder& city, Vector3 position, Vector3 forward, float speed, Controls controls) {
    auto lane = DrivingLane(city, position, controls.lane, controls.offset, m_travel);
    mHandBrake = mRight = 0;
    mForward = lane.valid ? controls.throttle * m_throttleScale : 0;
    mBrake = lane.valid ? controls.brake * m_brakeScale : 1;
    if (!lane.valid) return;
    m_travel = lane.tangent;

    // At 15 m/s a short aim distance makes the car countersteer too late.
    const float lookahead = std::clamp(1.4f + speed*0.40f, 1.8f, 7.5f);
    auto aim = lane.point;
    for (float d = 0.5f; d <= lookahead; d += 0.5f) {
        const auto next = Vector3Add(aim, Vector3Scale(lane.tangent, 0.5f));
        lane = city.GetLaneAt(next, controls.lane, controls.offset, lane.tangent);
        if (!lane.valid) break;
        aim = lane.point;
    }
    const auto toAim = Vector3Subtract(aim, position);
    const float turn = std::atan2(Vector3DotProduct(toAim, Vector3CrossProduct(forward, {0,1,0})),
                                  Vector3DotProduct(toAim, forward));
    mRight = std::clamp(1.6f * turn, -1.f, 1.f);
}
