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
    Models(straight);
    SkidMarks(straight);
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
    Lil::World().Clear();
    Lil::Assets::Unload();
    CloseAudioDevice();
    CloseWindow();
}
