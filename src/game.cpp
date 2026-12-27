#include <algorithm>
#include <cmath>
#include "Character.hpp"
#include "Heightmap.hpp"
#include "Car.hpp"
#include "CityLook.hpp"
#include "Components/LightComponent.hpp"
#include "Components/AnimatedModelComponent.hpp"
#include "Components/InstancedModelComponent.hpp"
#include "BuildingGeneratorComponent.hpp"
#include "CityBuilder.hpp"
#include "utils/FileHelper.hpp"
#include "lil3d/lil3d.h"

#include "Assets.hpp"
#include "Game.hpp"
#include "rlgl.h"

#include <LilEngine/LilEngine.hpp>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
constexpr float physics_step = 1.0f / 60.0f;
constexpr float render_scale = 0.5f;
constexpr int shadow_map_size = 128;
#else
constexpr float physics_step = 1.0f / 120.0f;
constexpr float render_scale = 1.0f;
constexpr int shadow_map_size = 4096;
#endif
RenderTexture2D render_texture;

Music ambient;
bool debug = false;

void InitGame();
void SetupInputs();
void UpdateGame();
void DrawGame();
void UpdateDrawFrame();

int main() {
    InitGame();

	#ifdef __EMSCRIPTEN__
	emscripten_set_main_loop(UpdateDrawFrame, 60, 1);
	#else

    while (!WindowShouldClose()) {
        UpdateDrawFrame();
    }

    #endif
    
    UnloadMusicStream(ambient);
    Lil::World().Clear();
    Lil::Assets::Unload();
    CityLook::Close(render_texture);
    Lil::Render::CloseWindow();

    return 0;
}

// Populate only the bundled example when the scene has no authored traffic.
static uuids::uuid followedCar{};
namespace {
struct ManagementCamera {
    Vector3 focus{}, goal{};
    float yaw = PI/4, targetYaw = PI/4;
    float distance = 86, targetDistance = 86;

    Camera Update(float frameTime) {
        const float seconds = std::min(frameTime, 0.1f);
        const float blend = 1.f - std::exp(-12.f * seconds);
        if (IsKeyPressed(KEY_Q)) targetYaw -= PI/2;
        if (IsKeyPressed(KEY_E)) targetYaw += PI/2;
        yaw += (targetYaw - yaw) * blend;
        if (std::abs(targetYaw - yaw) < 0.0001f) yaw = targetYaw;
        targetDistance = std::clamp(targetDistance * std::exp(-0.14f * GetMouseWheelMove()), 24.f, 190.f);
        distance += (targetDistance - distance) * blend;
        if (std::abs(targetDistance - distance) < 0.001f) distance = targetDistance;

        const Vector3 back{std::sin(yaw),0,std::cos(yaw)};
        const Vector3 right{back.z,0,-back.x};
        const auto held = [](int key, int arrow) { return int(IsKeyDown(key) || IsKeyDown(arrow)); };
        auto pan = right * float(held(KEY_D, KEY_RIGHT) - held(KEY_A, KEY_LEFT))
                 + back * float(held(KEY_S, KEY_DOWN) - held(KEY_W, KEY_UP));
        goal = goal + Vector3Normalize(pan) * (seconds * distance * 0.55f);
        constexpr float pitch = 37.f * DEG2RAD;
        if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) || IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
            const auto delta = GetMouseDelta();
            const float units = 2 * distance * std::tan(15.f * DEG2RAD) / std::max(1, GetScreenHeight());
            goal = goal - (right * delta.x + back * (delta.y / std::sin(pitch))) * units;
        }
        focus = Vector3Lerp(focus, goal, blend);
        if (Vector3DistanceSqr(focus, goal) < 0.000001f) focus = goal;
        const auto eye = focus + back * (distance * std::cos(pitch)) + Vector3{0,distance * std::sin(pitch),0};
        return {eye, focus, {0,1,0}, 30, CAMERA_PERSPECTIVE};
    }
} management;
bool chase = false;

// Drawing and picking must agree on the letterboxed game viewport.
Rectangle SceneViewport() {
    const float w = GetScreenWidth(), h = GetScreenHeight();
    const auto& texture = render_texture.texture;
    const float scale = std::min(w / texture.width, h / texture.height);
    const float width = texture.width * scale, height = texture.height * scale;
    return {(w - width)/2, (h - height)/2, width, height};
}

void SelectCar(Vector2 mouse) {
    const auto viewport = SceneViewport();
    if (viewport.width <= 0 || viewport.height <= 0 || !CheckCollisionPointRec(mouse, viewport)) return;
    const auto& texture = render_texture.texture;
    const Vector2 pixel{(mouse.x - viewport.x) * texture.width / viewport.width,
                        (mouse.y - viewport.y) * texture.height / viewport.height};
    auto* hit = Lil::World().PickActor(pixel, texture.width, texture.height, Game::GetCamera());
    if (auto* selected = dynamic_cast<Car*>(hit)) {
        followedCar = selected->GetID();
        chase = true;
    }
}

void CenterView() {
    for (auto& [id, actor] : Lil::World().Actors()) {
        if (auto* city = dynamic_cast<CityBuilder*>(actor.get())) {
            city->LayoutUpdate();
            management = {};
            management.focus = management.goal = city->CameraFocus();
            return;
        }
    }
}
}

static void InitTraffic() {
    auto& world = Lil::World();
    CityBuilder* city = nullptr;
    for (auto& [id, actor] : world.Actors()) {
        if (dynamic_cast<Car*>(actor.get())) {
            followedCar = id;
            return;
        }
        auto* candidate = dynamic_cast<CityBuilder*>(actor.get());
        if (candidate && candidate->m_map.Key() == "city_example.png" && candidate->m_collides)
            city = candidate;
    }
    if (!city) return;

    city->LayoutUpdate();
    auto spawn = [&](City::Cell cell, int direction, int model, float speed, bool overtakes) {
        const auto rotation = city->GetRotation();
        const auto p = Vector3Add(city->GetPosition(), Vector3RotateByQuaternion(cell.Center(), rotation));
        const auto heading = Vector3RotateByQuaternion(City::Steps[direction].Center(), rotation);
        const auto lane = city->GetLaneAt(p, Road::Right, 0, heading);
        if (!lane.valid) return;
        auto* car = world.CreateActor<Car>();
        car->SetCity(*city);
        car->m_model = model;
        car->m_cruise_speed = speed;
        car->m_overtakes = overtakes;
        car->SetPosition(Vector3Add(lane.point, {0,0.8f,0}));
        car->SetRotation(QuaternionFromAxisAngle({0,1,0}, std::atan2(lane.tangent.x, lane.tangent.z)));
        car->LayoutUpdate();
        if (followedCar.is_nil()) followedCar = car->GetID();
    };
    spawn({5,3}, 0, 2, 5, true);
    spawn({13,5}, 1, 4, 4, false);
    spawn({11,13}, 2, 0, 5, true);
    spawn({3,11}, 3, 1, 4, false);
}

void InitGame() {
    LIL3D_SetHint(LIL3D_HINT_SHADOW_MAP_SIZE, shadow_map_size);
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
    LIL3D_SetHint(LIL3D_HINT_OMNI_SHADOW_MAP_SIZE, 64);
#endif
    LIL3D_SetHint(LIL3D_HINT_SHADOW_FILTER, 0);
    SetConfigFlags(FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    CityLook::Configure();
#ifdef __EMSCRIPTEN__
    Lil::Render::InitWindow(EM_ASM_INT({ return window.innerWidth; }),
                            EM_ASM_INT({ return window.innerHeight; }), "game");
#else
    Lil::Render::InitWindow(0, 0, "game");
#endif

    int RENDER_W = GetScreenWidth() * render_scale;
    int RENDER_H = GetScreenHeight() * render_scale;
    Lil::Render::SetResolution(RENDER_W, RENDER_H);
    render_texture = CityLook::Init(RENDER_W, RENDER_H);
    SetTraceLogLevel(LOG_ALL);
    EnableCursor();
    SetWindowState(FLAG_WINDOW_RESIZABLE);
    SetTargetFPS(0);

    Lil::Engine().Get().Init();
    Game::Init();
    Lil::SceneManager().LoadScene("assets/scenes/scene.json");

    InitTraffic();
    CenterView();

    Lil::World().SetSimulationGoing(true);

    // ambient = LoadMusicStream("assets/mixkit-european-forest-ambience-1213.wav");
    // PlayMusicStream(ambient);

    Lil::Audio().SetSFXVolume(0.1f);

    SetupInputs();
}

void SetupInputs() {

}

void UpdateGame() {
    SetMusicVolume(ambient, Lil::Audio().GetSFXVolume());
    UpdateMusicStream(ambient);
    
    if (IsKeyPressed(KEY_P)) {
        if (IsCursorHidden()) EnableCursor();
        else {
            DisableCursor();
            SetMousePosition(GetScreenWidth()/2, GetScreenHeight()/2);
        }
    }

    static bool night = false;
    if (IsKeyPressed(KEY_N)) {
        night = !night;
        CityLook::SetPalette(night ? CityLook::night : CityLook::day);
    }
    static bool cutaways = true;
    if (IsKeyPressed(KEY_B)) cutaways = !cutaways;
    // Pick against the frame the player clicked, before traffic moves.
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !IsCursorHidden())
        SelectCar(GetMousePosition());
    if (IsKeyPressed(KEY_C)) chase = !chase;
    if (IsKeyPressed(KEY_HOME)) {
        chase = false;
        CenterView();
    }
    if (IsKeyPressed(KEY_ONE)) CityLook::outline.normals = !CityLook::outline.normals;
    if (IsKeyPressed(KEY_TWO)) CityLook::outline.depth = !CityLook::outline.depth;
    if (IsKeyPressed(KEY_O)) {
        static constexpr Color colors[] = {BLACK, {39,19,47,255}, {9,24,56,255}, WHITE};
        static int index = 0;
        index = (index + 1) % 4;
        CityLook::outline.color = colors[index];
    }
    if (IsKeyPressed(KEY_V)) debug = !debug;

    #ifndef __EMSCRIPTEN__
    if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();
    #endif

    Lil::Engine::Get().Update(GetFrameTime(), physics_step);
    auto* car = Lil::World().GetActor(followedCar);
    chase = chase && car;
    for (auto& [id, actor] : Lil::World().Actors())
        if (auto* city = dynamic_cast<CityBuilder*>(actor.get())) city->managementView = !chase && cutaways;
    if (!chase) {
        Game::GetCamera() = management.Update(GetFrameTime());
    } else {
        const auto p = car->GetPosition();
        auto forward = Vector3RotateByQuaternion({0,0,1}, car->GetRotation());
        forward.y = 0;
        forward = Vector3Normalize(forward);
        const auto right = Vector3CrossProduct(forward, {0,1,0});
        const auto eye = p - forward*6.f - right*2.6f + Vector3{0,3.1f,0};
        Game::GetCamera() = Camera{eye, p + forward*4.f + Vector3{0,0.6f,0}, {0,1,0}, 54, CAMERA_PERSPECTIVE};
    }
}

void DrawGame() {
    // A centimeter near plane loses depth precision at city scale. Keep
    // it proportional to the orbit radius, with room for close chase shots.
    const double nearPlane = chase ? 0.15 : management.distance * 0.025;
    rlSetClipPlanes(nearPlane, rlGetCullDistanceFar());
    Lil::Render::BeginView(Game::GetCamera(), {0, 0, float(render_texture.texture.width), float(render_texture.texture.height)}, &render_texture);
    Lil::Render::BeginScene();
        Lil::World().Draw();
    Lil::Render::EndScene();

    Lil::Render::BeginOverlay();
        if (debug) Lil::World().DebugDraw();
    Lil::Render::EndOverlay();

    BeginDrawing();
        
    ClearBackground(RAYBLACK);
    CityLook::Begin(render_texture, Game::GetCamera());
    const auto& texture = render_texture.texture;
    DrawTexturePro(texture, {0, 0, float(texture.width), -float(texture.height)},
                   SceneViewport(), {0,0}, 0, WHITE);
    EndShaderMode();
    Game::GetHUD().Draw();
    DrawFPS(100, 100);
    Lil::Input::Draw();

    EndDrawing();
}

void UpdateDrawFrame() {
    UpdateGame();
    DrawGame();
}
