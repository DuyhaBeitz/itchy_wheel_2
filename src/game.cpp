#include <algorithm>
#include <vector>
#include <cmath>
#include "Car.hpp"
#include "CityLook.hpp"
#include "Components/LightComponent.hpp"
#include "CityBuilder.hpp"
#include "lil3d/lil3d.h"

#include "Assets.hpp"
#include "Game.hpp"
#include "Tuning.hpp"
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

Car* SpawnCar(float distance, Road::Side side, int model) {
    const auto lane = city->GetLaneAt(city->RoadPoint(distance), side);
    auto* car = Lil::World().CreateActor<Car>();
    car->SetCity(*city);
    car->m_model = model;
    car->m_side = side;
    car->m_overtakeRoll = GetRandomValue(0, 99);
    Tuning::Apply(*car);
    car->SetPosition(lane.point + Vector3{0,0.8f,0});
    car->SetRotation(QuaternionFromAxisAngle({0,1,0}, std::atan2(lane.tangent.x, lane.tangent.z)));
    car->LayoutUpdate();
    return car;
}

void UpdateTraffic(float distance, bool initial = false) {
    float first[Road::LaneCount], last[Road::LaneCount];
    std::fill_n(first, Road::LaneCount, 160.f);
    std::fill_n(last, Road::LaneCount, -64.f);
    std::erase_if(traffic, [&](Car* car) {
        const float gap = city->RoadDistance(car->GetPosition()) - distance;
        if (gap < -56 || gap > 160) {
            Lil::World().DestroyActor(car);
            return true;
        }
        const int side = car->m_side - Road::OuterLeft;
        first[side] = std::min(first[side], gap);
        last[side] = std::max(last[side], gap);
        return false;
    });

    // Change only the gaps at the edges of the stream. Keep even the
    // longest new gap inside the 160 m despawn boundary.
    const float density = Tuning::Density();
    if (density == 0) return;
    const float spacing = 1.5f - density / 100.f;
    auto spawn = [&](float gap, Road::Side side) {
        traffic.push_back(SpawnCar(distance + gap, side, GetRandomValue(0, CarModels.count - 1)));
    };
    for (int side = 0; side < Road::LaneCount; ++side) {
        const auto lane = Road::Side(Road::OuterLeft + side);
        if (first[side] > -48 + 40 * spacing) spawn(-48, lane);
        if (last[side] < 0) {
            last[side] = initial ? (lane == Road::Right ? 24 : GetRandomValue(32, 56)) * spacing : 120.f;
            spawn(last[side], lane);
        }
        while (last[side] < std::min(100.f, 160 - 56 * spacing)) {
            last[side] += GetRandomValue(32, 56) * spacing;
            spawn(last[side], lane);
        }
    }
}

void InitRoad() {
    auto* sun = Lil::World().CreateComponent<LightComponent>();
    sun->m_range = 40;
    sun->SetRotation({-0.143076f, 0.245502f, -0.294332f, 0.912492f});
    sun->UpdateLight();
    city = Lil::World().CreateActor<CityBuilder>();
    city->StreamFourLanes(0);
    const float start = city->RoadDistance({0,0,0});
    player = SpawnCar(start, Road::Right, 0);
    player->m_autopilot = false;
    player->input.emplace();
    UpdateTraffic(start, true);
}

void ReadControls() {
    auto& input = *player->input;
    const bool left = IsKeyPressed(KEY_A) || IsKeyPressed(KEY_LEFT);
    const bool right = IsKeyPressed(KEY_D) || IsKeyPressed(KEY_RIGHT);
    input.lane = Road::Side(std::clamp(input.lane + right - left,
                                       int(Road::OuterLeft), int(Road::OuterRight)));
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
    Tuning::Load();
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
    if (IsKeyPressed(KEY_THREE)) CityLook::pixelize = !CityLook::pixelize;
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
    city->StreamFourLanes(p.z);
    const float distance = city->RoadDistance(p);
    UpdateTraffic(distance);

    // Follow the road heading even if the chassis spins.
    Game::GetCamera() = Camera{{p.x * 0.65f, p.y + 6.f, p.z - 10.f},
                               {p.x * 0.4f, p.y + 0.4f, p.z + 7.f}, {0,1,0}, 54, CAMERA_PERSPECTIVE};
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
    Tuning::Draw(SceneViewport(), Game::GetCamera(), *player, traffic);

    EndDrawing();
}

void UpdateDrawFrame() {
    UpdateGame();
    DrawGame();
}
