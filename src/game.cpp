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

#include "Assets.hpp"
#include "Game.hpp"
#include "rlgl.h"

#include <LilEngine/LilEngine.hpp>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

constexpr int target_fps = 120;
constexpr float dt = 1.0f / float(target_fps);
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
    SetConfigFlags(FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    CityLook::Configure();
#ifdef __EMSCRIPTEN__
    Lil::Render::InitWindow(EM_ASM_INT({ return window.innerWidth; }),
                            EM_ASM_INT({ return window.innerHeight; }), "game");
#else
    Lil::Render::InitWindow(0, 0, "game");
#endif
    
    float render_scale = 1.0f;
    int RENDER_W = GetScreenWidth() * render_scale;
    int RENDER_H = GetScreenHeight() * render_scale;
    Lil::Render::SetResolution(RENDER_W, RENDER_H);
    render_texture = CityLook::Init(RENDER_W, RENDER_H);
    SetTraceLogLevel(LOG_ALL);
    DisableCursor();
    SetWindowState(FLAG_WINDOW_RESIZABLE);
    SetTargetFPS(0);

    Lil::Engine().Get().Init();
    Game::Init();
    Lil::SceneManager().LoadScene("assets/scenes/scene1.json");

    InitTraffic();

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
    static bool overhead = false;
    if (IsKeyPressed(KEY_C)) overhead = !overhead;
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

    Lil::Engine::Get().Update(GetFrameTime(), dt);
    if (auto* car = Lil::World().GetActor(followedCar)) {
        const auto p = car->GetPosition();
        auto forward = Vector3RotateByQuaternion({0,0,1}, car->GetRotation());
        forward.y = 0;
        forward = Vector3Normalize(forward);
        const auto right = Vector3CrossProduct(forward, {0,1,0});
        const auto eye = p - forward*6.f - right*2.6f + Vector3{0,3.1f,0};
        Game::GetCamera() = overhead
            ? Camera{p + Vector3{0,42,0}, p, {0,0,-1}, 34, CAMERA_ORTHOGRAPHIC}
            : Camera{eye, p + forward*4.f + Vector3{0,0.6f,0}, {0,1,0}, 54, CAMERA_PERSPECTIVE};
    }
}

static void DrawTextureProFitted(Texture2D texture, Rectangle target, Color tint) {
    Rectangle source = { 0.0f, 0.0f, (float)texture.width, -(float)texture.height };

    float scaleX = target.width / (float)texture.width;
    float scaleY = target.height / (float)texture.height;

    float scale = (scaleX < scaleY) ? scaleX : scaleY;

    float scaledWidth = texture.width * scale;
    float scaledHeight = texture.height * scale;

    Rectangle dest = {
        target.x + (target.width - scaledWidth) * 0.5f,
        target.y + (target.height - scaledHeight) * 0.5f,
        scaledWidth,
        scaledHeight
    };

    Vector2 origin = { 0.0f, 0.0f };
    DrawTexturePro(texture, source, dest, origin, 0.0f, tint);
}

void DrawGame() {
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
    DrawTextureProFitted(render_texture.texture, {0, 0, float(GetScreenWidth()), float(GetScreenHeight())}, WHITE);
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
