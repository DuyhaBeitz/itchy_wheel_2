#include "Character.hpp"
#include "Heightmap.hpp"
#include "Car.hpp"
#include "Components/LightComponent.hpp"
#include "Components/AnimatedModelComponent.hpp"
#include "Components/InstancedModelComponent.hpp"
#include "Components/ParticleEmitterComponent.hpp"
#include "BuildingGeneratorComponent.hpp"
#include "CityBuilder.hpp"

#include <LilEngine/LilEngine.hpp>
#include <LilEditor/LilEditor.hpp>
#include <rlgl.h>

constexpr int target_fps = 120;
constexpr float dt = 1.0f / float(target_fps);

int main() {
    Lil::Render::InitWindow(1920, 1080, "editor");
    SetTraceLogLevel(LOG_ALL);
    DisableCursor();
    SetWindowState(FLAG_WINDOW_RESIZABLE);

    Lil::Engine().Get().Init();

    Lil::Editor::Get().Init();
    // The free camera still needs close inspection of individual models.
    rlSetClipPlanes(0.25, rlGetCullDistanceFar());

    while (!WindowShouldClose()) {
        Lil::Editor::Get().Update(GetFrameTime(), dt);
        CityBuilder::ProcessPopulationRequests();
        BeginDrawing();
        Lil::Editor::Get().Draw();
        EndDrawing();
    }

    Lil::Editor::Get().Close();
    Lil::World().Clear();
    Lil::Assets::Unload();
    CloseAudioDevice();
    CloseWindow();

    return 0;
}