#include "Car.hpp"
#include "CityBuilder.hpp"
#include "LilEngine.hpp"
#include <sstream>
#include <stdexcept>

namespace {
void Check(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

void Snapshot() {
    City::Traffic traffic;
    const auto a = uuids::uuid::from_string("11111111-1111-1111-1111-111111111111").value();
    const auto b = uuids::uuid::from_string("22222222-2222-2222-2222-222222222222").value();
    City::CarState car{a, {-8,0,0}, {2,0,0}, 3, 1, 5};
    traffic.Report(car);
    Check(!traffic.At(car.position, 0), "early publication");
    traffic.Publish();
    Check(traffic.At({-11,0,1},0), "footprint across grid boundary");
    Check(!traffic.At({-8,0,2},0.9f), "outside footprint");
    Check(traffic.At({-8,0,2},1), "radius touches side");
    Check(!traffic.At(car.position,1,a), "self exclusion");
    Check(traffic.InBox({-8,0,-4}, {0,0,1}, 3, 0.5f), "crossing box contact");
    Check(!traffic.InBox({-8,0,-4}, {0,0,1}, 2.9f, 0.5f), "box gap");
    Check(!traffic.InBox({-8,0,0}, {1,0,1}, 5, 1, a), "box self exclusion");
    Check(!traffic.InBox({-4,0,2}, {1,0,-1}, 4, 0.3f), "angled box near miss");
    car.position = {16,0,16};
    traffic.Report(car);
    car.id = b;
    traffic.Report(car);
    Check(!traffic.At(car.position,0) && traffic.Find(a)->position.x == -8, "snapshot changed mid-frame");
    traffic.Publish();
    Check(traffic.Count() == 2 && traffic.At(car.position,0)->id == a, "deterministic tie");
    traffic.Report(car);
    car.id = a;
    traffic.Report(car);
    traffic.Report(car);
    traffic.Publish();
    Check(traffic.Count() == 2 && traffic.At(car.position,0)->id == a, "report order or duplicates");
    traffic.Publish();
    Check(!traffic.Count() && !traffic.At(car.position,0), "stale traffic");
}

Car* Spawn(float x, float z, int model, float speed) {
    auto* car = Lil::World().CreateActor<Car>();
    car->m_model = model;
    car->m_cruise_speed = speed;
    car->SetPosition({x,1.3f,z});
    car->SetRotation(QuaternionFromAxisAngle({0,1,0}, PI/2));
    return car;
}

void Step(int frames) {
    for (int i = 0; i < frames; ++i) Lil::World().Update(1.f/60,1.f/120);
}

CityBuilder* Start(Lil::Assets::Texture map) {
    auto& world = Lil::World();
    world.Clear();
    world.SetSimulationGoing(true);
    auto* city = world.CreateActor<CityBuilder>();
    city->m_map = map;
    return city;
}

void MovingSpawn() {
    auto* city = Start({});
    city->StreamFourLanes(0);
    auto* player = Lil::World().CreateActor<Car>();
    player->m_autopilot = false;
    player->SpawnOnLane(city->GetLaneAt({0,0,0}, Road::Right));
    Step(10);

    const auto lane = city->GetLaneAt({0,0,50}, Road::Left);
    auto* car = Lil::World().CreateActor<Car>();
    car->m_side = Road::Left;
    car->m_cruise_speed = 12;
    car->SpawnOnLane(lane);
    Step(2);
    const auto* state = city->GetCar(car->GetID());
    Check(state && std::abs(state->speed - 12) < 0.3f, "traffic must enter at cruise speed");
    Step(13);
    const auto travel = Vector3Subtract(car->GetPosition(), lane.point);
    Check(Vector3DotProduct(travel, lane.tangent) > 2.7f, "traffic must roll along the lane immediately");
    Check(std::abs(player->GetPosition().z) < 0.05f, "manual car must start at rest");
}

void DriveRoad() {
    auto* city = Start({});
    city->StreamRoad(0);
    auto* car = Spawn(-2, 0, 0, 0);
    car->SetRotation(QuaternionIdentity());
    car->m_autopilot = false;
    car->input = Car::Controls{Road::Right, 1};
    Step(60);
    car->input->lane = Road::Left;
    for (int i = 0; i < 215; ++i) {
        city->StreamRoad(car->GetPosition().z);
        Step(1);
    }
    const auto p = car->GetPosition();
    Check(p.z > 30 && std::abs(p.x - 2) < 0.4f, "lane change on streamed road");
    Check(city->CarCount() == 1, "manual car missing from traffic");
    car->input = Car::Controls{Road::Left, 0, 1};
    Step(300);
    const float stopped = car->GetPosition().z;
    Step(60);
    Check(std::abs(car->GetPosition().z - stopped) < 0.2f, "manual braking");
}

Car* StreetCar(float z, int model, float speed, Road::Side side = Road::Right) {
    auto* car = Spawn(side == Road::Right ? -2 : 2, z, model, speed);
    car->m_side = side;
    car->SetRotation(QuaternionIdentity());
    return car;
}

void FourLanes() {
    for (auto side : {Road::Left, Road::Right}) {
        auto* city = Start({});
        city->StreamFourLanes(0);
        for (float z : {0.f, 70.f, 140.f}) {
            city->StreamFourLanes(z);
            for (int i = Road::OuterLeft; i <= Road::OuterRight; ++i) {
                const auto lane = city->GetLaneAt({0,0,90}, Road::Side(i), 0, {0,0,-1});
                Check(lane.valid && lane.point.x == 2 - 4*i && lane.tangent.z == 1,
                      "four lane centers and heading must survive streaming");
                Check(city->RoadPoint(city->RoadDistance(lane.point)).z == 90, "straight progress");
            }
        }
        city->StreamFourLanes(0);
        auto* car = StreetCar(0, 2, 16, side);
        car->m_overtakes = true;
        StreetCar(15, 4, 3, side);
        StreetCar(2, 0, 0, side == Road::Left ? Road::Right : Road::Left);
        Step(210);
        const auto target = side == Road::Left ? Road::OuterLeft : Road::OuterRight;
        Check(car->m_side == target && std::abs(car->GetPosition().x - (2 - 4*target)) < 0.5f,
              "pass into the free outside lane");
    }
}

void QueuePass() {
    auto* city = Start({});
    city->StreamRoad(0);
    auto* car = StreetCar(0, 2, 16, Road::Left);
    car->m_overtakes = true;
    car->m_clearance = 1.5f;
    auto* taxi = StreetCar(13, 2, 16, Road::Left);
    auto* van = StreetCar(22, 4, 3, Road::Left);
    auto* blocker = StreetCar(2, 0, 0);
    car->m_squeeze = 1;
    Step(15);
    Check(!car->IsPassing(), "occupied adjacent lane must block even maximum squeeze");
    Lil::World().DestroyActor(blocker);
    Step(10);
    Check(car->IsPassing(), "equal cruise taxi in a slower queue should not prevent passing");
    for (int i = 0; i < 480; ++i) {
        Step(1);
        const auto p = car->GetPosition();
        for (auto* other : {taxi, van}) {
            const auto q = other->GetPosition();
            if (std::abs(p.z-q.z) < 4)
                Check(q.x-p.x > 2, "clipped queue during lane change");
        }
        if (p.z < van->GetPosition().z + 12) continue;
        Check(!car->IsPassing() && car->m_side == Road::Right && std::abs(p.x+2) < 0.4f,
              "driver should keep the new lane after passing the queue");
        return;
    }
    Check(false, "failed to clear queue");
}

void FollowingDistance() {
    auto* city = Start({});
    city->StreamRoad(0);
    auto* car = StreetCar(0, 0, 6);
    car->m_clearance = 12;
    car->m_squeeze = 1;
    StreetCar(25, 4, 0);
    Step(420);
    const float stopped = car->GetPosition().z;
    Check(stopped > 5 && stopped < 11 && car->GetVehicleState().speed < 0.2f,
          "maximum squeeze must preserve normal following distance");
    car->m_overtakes = true;
    Step(120);
    Check(car->IsPassing() || car->m_side == Road::Left,
          "large following distance must not keep a driver outside passing range");
}

void PassingMargin() {
    auto* city = Start({});
    city->StreamRoad(0);
    auto* car = StreetCar(0, 0, 9);
    car->m_overtakes = true;
    car->m_clearance = 24; // Maximum tuned following gap must not veto a tight pass.
    car->m_squeeze = 0;
    StreetCar(14, 4, 0);
    StreetCar(-8, 1, 0, Road::Left);
    Step(10);
    Check(!car->IsPassing(), "cautious driver should wait for more space behind");
    car->m_squeeze = 1;
    Step(5);
    Check(car->IsPassing(), "decisive driver should use a clear lane beside a parked car");
}

void OneWayBends() {
    for (auto side : {Road::Left, Road::Right}) {
        auto* city = Start({});
        city->StreamRoad(0);
        const float start = city->RoadDistance({});
        float previous = start - 1;
        for (float d = 0; d < 180; d += 0.5f) {
            const auto p = city->RoadPoint(start + d);
            const auto lane = city->GetLaneAt(p, side);
            const auto spun = city->GetLaneAt(lane.point, side, 0, Vector3Negate(lane.tangent));
            Check(lane.valid && spun.valid && Vector3DotProduct(lane.tangent, spun.tangent) > 0.99f,
                  "one-way lane reversed after spin");
            const float progress = city->RoadDistance(lane.point);
            Check(progress > previous && progress - previous < 1.5f, "discontinuous bend progress");
            previous = progress;
        }

        const auto lane = city->GetLaneAt({}, side);
        auto* car = Spawn(lane.point.x, 0, 0, 7);
        car->SetRotation(QuaternionIdentity());
        car->m_side = side;
        car->m_autopilot = side == Road::Right;
        car->input = Car::Controls{side};
        for (int i = 0; i < 4200 && car->GetPosition().z < 112; ++i) {
            city->StreamRoad(car->GetPosition().z);
            if (!car->m_autopilot) {
                const auto* state = city->GetCar(car->GetID());
                const float speed = state ? state->speed : 0;
                car->input->throttle = std::clamp(3.f - speed, 0.f, 1.f);
            }
            Step(1);
        }
        const auto p = car->GetPosition();
        const auto end = city->GetLaneAt(p, side);
        Check(p.z >= 112 && end.valid && std::abs(p.x - end.point.x) < 0.5f,
              car->m_autopilot ? "autopilot missed bends" : "manual car missed bends");

        // A backwards chassis should steer back toward the route, even when
        // the car happens to be centered perfectly in its assigned lane.
        auto* backwards = Spawn(lane.point.x, 40, 0, 0);
        backwards->SetRotation(QuaternionFromAxisAngle({0,1,0}, PI));
        backwards->m_side = side;
        backwards->m_autopilot = car->m_autopilot;
        backwards->input = Car::Controls{side};
        Step(3);
        Check(std::abs(backwards->mRight) > 0.9f, "backwards car adopted reversed travel");
    }
}

void TireGrip(Lil::Assets::Texture map) {
    auto brakingDistance = [&](float grip) {
        Start(map);
        auto* car = Spawn(12,18,0,15);
        Step(300);
        Check(car->GetVehicleState().speed > 10, "grip test failed to reach speed");
        const float start = car->GetPosition().x;
        car->m_tireFriction = grip;
        car->m_autopilot = false;
        car->input = Car::Controls{Road::Right, 0, 1};
        Step(300);
        return car->GetPosition().x - start;
    };
    const float lowGrip = brakingDistance(0.5f);
    Check(brakingDistance(1.2f) < lowGrip - 1, "live tire grip should shorten hard braking");
}

void SkidSpeeds(Lil::Assets::Texture map) {
    for (float speed : {3.f, 5.f, 6.f, 8.f, 10.f, 15.f, 20.f}) {
        auto* city = Start(map);
        auto* car = Spawn(12,18,0,speed);
        Step(420);
        Check(!city->SkidMarkCount(), "straight driving left tire marks");
        car->m_autopilot = false;
        Step(1);
        car->mHandBrake = 1;
        car->mRight = 0.7f;
        Step(119);
        if (speed <= 3)
            Check(!city->SkidMarkCount(), "low speed stop left tire marks");
        else
            Check(city->SkidMarkCount() > 0, "skid left no marks");
    }
}

void SkidMarks(Lil::Assets::Texture map) {
    auto* city = Start(map);
    auto* car = Spawn(12,18,0,0);
    auto* sidewalk = Spawn(12,10,0,0);
    car->m_autopilot = sidewalk->m_autopilot = false;
    Step(30);
    Check(!city->SkidMarkCount(), "stationary tires");
    sidewalk->mForward = 1;
    Step(90);
    Check(!city->SkidMarkCount(), "sidewalk should stay clean");
    car->mForward = 1;
    Step(120);
    car->mHandBrake = car->mRight = 1;
    Step(30);
    Check(city->SkidMarkCount() > 0, "skidding tires");
    Lil::World().DestroyActor(car);
    Lil::World().DestroyActor(sidewalk);
    Step(60);
    Check(city->SkidMarkCount() > 0, "marks outlive the vehicle");
    Step(720);
    Check(!city->SkidMarkCount(), "expired skid marks");
}

void Passing(Lil::Assets::Texture map, bool overtakes, bool blocked) {
    auto* city = Start(map);
    auto* car = Spawn(12,18,0,5);
    car->m_overtakes = overtakes;
    auto* lead = Spawn(34,18,1,0);
    if (blocked) Spawn(43,14,1,0)->SetRotation(QuaternionFromAxisAngle({0,1,0},-PI/2));
    Step(900);
    Check(city->CarCount() == (blocked ? 3 : 2), "car registration");
    Check(std::abs(lead->GetPosition().x - 34) < 0.2f, "lead car pushed");
    const auto p = car->GetPosition();
    if (overtakes && !blocked)
        Check(p.x > 55 && std::abs(p.z - 18) < 0.3f && !car->IsPassing(), "pass and merge");
    else
        Check(p.x > 22 && p.x < 30 && car->GetVehicleState().speed < 0.2f, "stop behind car");
    Lil::World().DestroyActor(lead);
    Step(1);
    Check(city->IsFree({34,0,18}), "removed car");
}

void RollingPass(Lil::Assets::Texture map) {
    Start(map);
    auto* car = Spawn(12,18,0,10);
    auto* van = Spawn(52,18,4,3);
    car->m_overtakes = true;
    bool started = false;
    for (int i = 0; i < 900; ++i) {
        Step(1);
        started |= car->IsPassing();
        if (!started) continue;
        Check(car->GetVehicleState().speed > 5, "unnecessary braking during pass");
        const auto p = car->GetPosition();
        const auto q = van->GetPosition();
        if (std::abs(p.x - q.x) < 3)
            Check(std::abs(p.z - q.z) > 1.8f, "insufficient lateral clearance");
        if (!car->IsPassing() && p.x > q.x + 6 && std::abs(p.z - 18) < 0.3f) return;
    }
    Check(false, "rolling pass did not complete");
}

void PassingFromMatchedSpeed(Lil::Assets::Texture map) {
    auto* city = Start(map);
    auto* car = Spawn(12,18,0,5);
    auto* lead = Spawn(23,18,1,5);
    car->m_overtakes = true;
    Step(180);
    Check(!car->IsPassing(), "equal cruise targets should stay in lane");
    Check(std::abs(car->GetVehicleState().speed - lead->GetVehicleState().speed) < 0.2f,
          "cars should be travelling at matching speeds");
    car->m_cruise_speed = 5.75f;
    Step(1);
    Check(city->GetCar(car->GetID())->desiredSpeed == 5.75f, "reported cruise target");
    Check(car->IsPassing(), "higher desired speed should allow passing immediately");
}

void SlowScenePass(Lil::Assets::Texture loop) {
    Start(loop);
    auto* sedan = Spawn(101.58f,32.05f,0,5);
    auto* van = Spawn(101.93f,57.07f,4,1);
    sedan->SetRotation(QuaternionIdentity());
    van->SetRotation(QuaternionIdentity());
    sedan->m_overtakes = true;
    int leaningFrames = 0;
    for (int i = 0; i < 15*60; ++i) {
        Step(1);
        if (!sedan->IsPassing()) continue;
        const auto side = Vector3RotateByQuaternion({0,0,1}, sedan->ChassisTransform().rotation);
        if (std::abs(side.y) > std::sin(3.f * DEG2RAD)) ++leaningFrames;
    }
    Check(leaningFrames >= 30, "low-speed pass should show sustained body roll");
    Check(!sedan->IsPassing() && sedan->GetPosition().z > van->GetPosition().z + 6,
          "sedan failed to pass slow van before the turn");
}

void ScenePass(Lil::Assets::Texture loop) {
    Start(loop);
    auto* sedan = Spawn(101.88f,28.18f,0,15);
    auto* van = Spawn(101.65f,57.07f,4,1);
    sedan->SetPosition({101.88f,1.25f,28.18f});
    van->SetPosition({101.65f,1.64f,57.07f});
    sedan->SetRotation(QuaternionIdentity());
    van->SetRotation(QuaternionIdentity());
    sedan->m_overtakes = true;
    sedan->m_pass_offset = -10;
    float peak = 0;
    for (int i = 0; i < 7*60; ++i) {
        Step(1);
        const auto p = sedan->GetPosition();
        const auto q = van->GetPosition();
        Check(p.x > 101 && p.x < 107, "lane change crossed the curb");
        if (std::abs(p.z - q.z) < 4.5f)
            Check(p.x - q.x > 2.2f, "sedan clipped the van");
        if (sedan->IsPassing()) {
            // The model's local Z axis runs across the chassis.
            const auto side = Vector3RotateByQuaternion({0,0,1}, sedan->ChassisTransform().rotation);
            peak = std::max(peak, std::abs(std::asin(side.y)) * RAD2DEG);
        }
    }
    Check(peak > 2 && peak < 6, "expected visible but modest body roll");
    const auto end = sedan->GetPosition();
    Check(end.z > 90 && std::abs(end.x - 102) < 0.6f, "sedan failed to merge before bend");
}

void RepeatPass(Lil::Assets::Texture loop) {
    Start(loop);
    auto* sedan = Spawn(101.7f,28.57f,0,15);
    auto* van = Spawn(101.65f,34.94f,4,3);
    sedan->SetRotation(QuaternionIdentity());
    van->SetRotation(QuaternionIdentity());
    sedan->m_overtakes = true;
    sedan->m_pass_offset = -4;
    int completed = 0;
    bool passing = false;
    for (int i = 0; i < 60*60; ++i) {
        Step(1);
        if (passing && !sedan->IsPassing()) ++completed;
        passing = sedan->IsPassing();
    }
    Check(completed >= 2, "sedan should pass the van again on the next clear straight");
}

void CrossingTraffic(Lil::Assets::Texture loop) {
    Start(loop);
    auto* sedan = Spawn(26,98,0,15);
    auto* van = Spawn(26,88,4,3);
    sedan->SetRotation(QuaternionFromAxisAngle({0,1,0}, PI));
    van->SetRotation(QuaternionFromAxisAngle({0,1,0}, PI));
    sedan->m_overtakes = true;
    auto* cross = Spawn(40,62,1,0);
    cross->SetRotation(QuaternionFromAxisAngle({0,1,0}, -PI/2));
    Step(30);
    Check(!sedan->IsPassing(), "occupied cross street must block a pass");
    Lil::World().DestroyActor(cross);
    Step(30);
    Check(sedan->IsPassing(), "clear crossing should permit a straight pass");
}

void JunctionPriority() {
    Lil::Assets::Texture map("test-cross.png");
    auto image = GenImageColor(17,17,WHITE);
    for (int i = 0; i < 17; ++i) {
        ImageDrawPixel(&image,8,i,BLACK);
        ImageDrawPixel(&image,i,8,BLACK);
    }
    auto texture = LoadTextureFromImage(image);
    Lil::Assets::TextureAdd(map, texture);
    UnloadImage(image);
    Start(map);
    auto* east = Spawn(40,66,0,7);
    auto* south = Spawn(62,40,0,7);
    south->SetRotation(QuaternionIdentity());
    auto* west = Spawn(88,62,0,7);
    west->SetRotation(QuaternionFromAxisAngle({0,1,0},-PI/2));
    auto* north = Spawn(66,88,0,7);
    north->SetRotation(QuaternionFromAxisAngle({0,1,0},PI));
    for (int i = 0; i < 60*20; ++i) {
        Step(1);
        int inside = 0;
        for (auto* car : {east, south, west, north}) {
            auto p = car->GetPosition();
            if (std::abs(p.x-64) < 4 && std::abs(p.z-64) < 4) ++inside;
        }
        Check(inside <= 1, "simultaneous junction entry");
    }
    Check(east->GetPosition().x > 75 && south->GetPosition().z > 75 &&
          west->GetPosition().x < 53 && north->GetPosition().z < 53, "junction deadlock");
}

void MergeSpace(Lil::Assets::Texture map) {
    Start(map);
    auto* car = Spawn(12,18,0,5);
    car->m_overtakes = true;
    Spawn(25,18,4,0);
    auto* queue = Spawn(32,18,0,0);
    Step(240);
    Check(!car->IsPassing() && car->GetPosition().x < 22, "passed into blocked merge");
    Lil::World().DestroyActor(queue);
    Step(15);
    Check(car->IsPassing(), "failed to use newly open merge");
}

void LateOncoming(Lil::Assets::Texture map) {
    Start(map);
    auto* car = Spawn(12,18,0,6);
    car->m_overtakes = true;
    auto* van = Spawn(26,18,4,2);
    for (int i = 0; i < 180 && !car->IsPassing(); ++i) Step(1);
    Check(car->IsPassing(), "missing initial pass");
    Step(25);
    auto* other = Spawn(car->GetPosition().x + 20,14,0,5);
    other->SetRotation(QuaternionFromAxisAngle({0,1,0},-PI/2));
    Step(60*8);
    Check(other->GetPosition().x < car->GetPosition().x && van->GetPosition().x > 35,
          "oncoming driver and passer blocked each other");
}

void Oncoming(Lil::Assets::Texture map) {
    Start(map);
    auto* car = Spawn(12,18,0,5);
    car->m_overtakes = true;
    Spawn(34,18,1,0);
    Spawn(77,14,1,5)->SetRotation(QuaternionFromAxisAngle({0,1,0},-PI/2));
    Step(360);
    Check(!car->IsPassing() && car->GetPosition().x < 30, "wait for approaching vehicle");
    Step(900);
    Check(car->GetPosition().x > 45 && !car->IsPassing(), "resume after oncoming car");
}

void Populate(Lil::Assets::Texture map) {
    auto& world = Lil::World();
    auto* city = Start(map);
    world.SetSimulationGoing(false);
    city->SetPosition({50,0,-20});
    city->SetRotation(QuaternionFromAxisAngle({0,1,0}, PI/2));
    auto* authored = Spawn(68,-32,4,2);
    city->m_target_cars = 6;
    city->m_min_cruise_speed = city->m_max_cruise_speed = 7;
    city->m_overtake_percent = 100;
    city->m_populate_cars = true;
    CityBuilder::ProcessPopulationRequests();
    Check(!city->m_populate_cars && world.Actors().size() == 7, "populate to target once");
    Check(authored->m_cruise_speed == 2 && authored->GetPosition().z == -32, "changed authored car");
    std::vector<Vector3> positions{authored->GetPosition()};
    Car* edited = nullptr;
    for (auto& [id, actor] : world.Actors()) {
        auto* car = dynamic_cast<Car*>(actor.get());
        if (!car || car == authored) continue;
        const auto p = car->GetPosition();
        const auto forward = Vector3RotateByQuaternion({0,0,1}, car->GetRotation());
        const auto lane = city->GetLaneAt(p, Road::Right, 0, forward);
        Check(lane.valid && Vector3DotProduct(forward, lane.tangent) > 0.99f &&
              Vector3Distance(p, Vector3Add(lane.point, {0,0.8f,0})) < 0.01f, "misaligned spawn");
        for (auto q : positions) Check(Vector3Distance(p,q) > 15.99f, "overlapping spawns");
        positions.push_back(p);
        Check(car->m_overtakes && car->m_cruise_speed == 7, "traffic controls");
        edited = car;
    }
    Check(edited != nullptr, "no generated cars");
    const auto id = edited->GetID();
    const auto moved = Vector3Add(edited->GetPosition(), {0,0,1});
    edited->SetPosition(moved);
    edited->m_model = 2;
    edited->m_cruise_speed = 3;
    city->m_rebuild = true;
    world.UpdateActorLayout();
    Check(city->PopulateCars() == 0, "repopulating duplicated cars");
    std::stringstream scene;
    { ArchiveOut out(scene); out(world); }
    { ArchiveIn in(scene); in(world); }
    world.UpdateActorLayout();
    auto* restored = dynamic_cast<Car*>(world.GetActor(id));
    Check(restored && restored->m_model == 2 && restored->m_cruise_speed == 3 &&
          Vector3Distance(restored->GetPosition(), moved) < 0.01f, "lost edited car");
    world.SetSimulationGoing(true);
    Step(60);
    Check(world.Actors().size() == 7, "simulation duplicated cars");
}

void Models(Lil::Assets::Texture map) {
    auto& world = Lil::World();
    Start(map);
    for (int model = 0; model < int(CarModels.count); ++model)
        Spawn(12 + 18*model,18,model,3);
    world.UpdateActorLayout();
    std::stringstream scene;
    { ArchiveOut out(scene); out(world); }
    { ArchiveIn in(scene); in(world); }
    Step(180);
    int count = 0;
    for (auto& [id, actor] : world.Actors()) {
        auto* car = dynamic_cast<Car*>(actor.get());
        if (!car) continue;
        ++count;
        Check(Lil::Assets::ModelExists(car->m_vehicle_config.chassis_model), "missing model");
        Check(car->GetPosition().x > 15 + 18*car->m_model && car->GetVehicleState().grounded[0],
              CarModels.labels[car->m_model].data());
    }
    Check(count == int(CarModels.count), "restore cars");
}
}

int main(int argc, char**) {
    Snapshot();
    if (argc == 1) return 0;
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    Lil::Render::InitWindow(800,600,"traffic tests");
    SetTraceLogLevel(LOG_WARNING);
    Lil::Engine::Get().Init();
    Lil::Assets::Texture straight("test-straight.png"), loop("test-loop.png");
    auto image = GenImageColor(28,5,WHITE);
    for (int x = 0; x < 28; ++x) ImageDrawPixel(&image,x,2,BLACK);
    auto roadTexture = LoadTextureFromImage(image);
    Lil::Assets::TextureAdd(straight,roadTexture);
    UnloadImage(image);
    auto loopTexture = LoadTexture("assets/city_example.png");
    Lil::Assets::TextureAdd(loop,loopTexture);
    MovingSpawn();
    DriveRoad();
    OneWayBends();
    FollowingDistance();
    PassingMargin();
    QueuePass();
    JunctionPriority();
    MergeSpace(straight);
    LateOncoming(straight);
    Populate(straight);
    Models(straight);
    SkidMarks(straight);
    TireGrip(straight);
    SkidSpeeds(straight);
    Passing(straight,false,false);
    Passing(straight,true,false);
    Passing(straight,true,true);
    RollingPass(straight);
    PassingFromMatchedSpeed(straight);
    Oncoming(straight);
    SlowScenePass(loop);
    ScenePass(loop);
    RepeatPass(loop);
    CrossingTraffic(loop);
    Start(loop);
    auto* car = Spawn(40,26,0,5);
    Step(2400);
    Check(car->GetPosition().z > 99, "south side of loop");
    Step(1800);
    Check(car->GetPosition().x > 40 && std::abs(car->GetPosition().z - 26) < 1, "completed loop");
    FourLanes();
    Lil::World().Clear();
    Lil::Assets::Unload();
    CloseAudioDevice();
    CloseWindow();
}
