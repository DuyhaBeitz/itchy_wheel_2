#include <algorithm>
#include <vector>
#include "Car.hpp"
#include "CityLook.hpp"
#include "Components/LightComponent.hpp"
#include "CityBuilder.hpp"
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

namespace {
Rectangle SceneViewport() {
    const float w = GetScreenWidth(), h = GetScreenHeight();
    const auto& texture = render_texture.texture;
    const float scale = std::min(w / texture.width, h / texture.height);
    const float width = texture.width * scale, height = texture.height * scale;
    return {(w - width)/2, (h - height)/2, width, height};
}

CityBuilder* city;
Car* player;
std::vector<Car*> traffic;

Car* SpawnCar(float z, bool incoming, int model) {
    auto* car = Lil::World().CreateActor<Car>();
    car->SetCity(*city);
    car->m_model = model;
    const Vector3 heading{0, 0, incoming ? -1.f : 1.f};
    const auto lane = city->GetLaneAt({0,0,z}, Road::Right, 0, heading);
    car->SetPosition(lane.point + Vector3{0,0.8f,0});
    car->SetRotation(QuaternionFromAxisAngle({0,1,0}, incoming ? PI : 0.f));
    car->LayoutUpdate();
    return car;
}

void UpdateTraffic(float z) {
    float last = z - 64, incoming = z - 64, first = z + 160;
    std::erase_if(traffic, [&](Car* car) {
        const float at = car->GetPosition().z;
        if (at < z - 56 || at > z + 160) {
            Lil::World().DestroyActor(car);
            return true;
        }
        if (Vector3RotateByQuaternion({0,0,1}, car->GetRotation()).z < 0) {
            incoming = std::max(incoming, at);
        } else {
            first = std::min(first, at);
            last = std::max(last, at);
        }
        return false;
    });

    auto spawn = [&](float at, bool oncoming) {
        auto* car = SpawnCar(at, oncoming, GetRandomValue(0, CarModels.count - 1));
        car->m_cruise_speed = float(GetRandomValue(int(city->m_min_cruise_speed), int(city->m_max_cruise_speed)));
        car->m_overtakes = GetRandomValue(0, 99) < city->m_overtake_percent;
        traffic.push_back(car);
    };
    // Fill ahead as we gain on traffic, and from behind when it gains on us.
    if (first > z - 8) spawn(z - 48, false);
    if (last < z - 56) {
        last = z + 24;
        spawn(last, false);
    }
    while (last < z + 100) {
        last += GetRandomValue(32, 52);
        spawn(last, false);
    }
    if (incoming < z - 56) {
        incoming = z + 50;
        spawn(incoming, true);
    }
    while (incoming < z + 88) {
        incoming += GetRandomValue(44, 68);
        spawn(incoming, true);
    }
}

void InitRoad() {
    auto* sun = Lil::World().CreateComponent<LightComponent>();
    sun->m_range = 40;
    sun->SetRotation({-0.143076f, 0.245502f, -0.294332f, 0.912492f});
    sun->UpdateLight();
    city = Lil::World().CreateActor<CityBuilder>();
    city->StreamRoad(0);
    player = SpawnCar(0, false, 0);
    player->m_autopilot = false;
    player->input.emplace();
    UpdateTraffic(0);
}

void ReadControls() {
    auto& input = *player->input;
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) input.lane = Road::Left;
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) input.lane = Road::Right;
    input.brake = IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN);
    input.throttle = !input.brake && (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP));
}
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
    InitRoad();
    Lil::World().SetSimulationGoing(true);

    // ambient = LoadMusicStream("assets/mixkit-european-forest-ambience-1213.wav");
    // PlayMusicStream(ambient);

    Lil::Audio().SetSFXVolume(0.1f);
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

    ReadControls();
    Lil::Engine::Get().Update(GetFrameTime(), physics_step);
    const auto p = player->GetPosition();
    city->StreamRoad(p.z);
    UpdateTraffic(p.z);

    // Follow the road axis so steering corrections don't swing the view.
    Game::GetCamera() = Camera{p + Vector3{2.6f, 4.6f, -8.f},
                               p + Vector3{0, 0.4f, 5.f}, {0,1,0}, 54, CAMERA_PERSPECTIVE};
}

void DrawGame() {
    rlSetClipPlanes(0.15, rlGetCullDistanceFar());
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

    EndDrawing();
}

void UpdateDrawFrame() {
    UpdateGame();
    DrawGame();
}
