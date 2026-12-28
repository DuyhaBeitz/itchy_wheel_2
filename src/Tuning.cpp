#include "Tuning.hpp"
#include "Car.hpp"
#include "Assets/Paths.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>

namespace Tuning {
namespace {
struct Profile {
    float throttle = 100, brake = 100, lift = .1f;
    float speed = 6, passing = 60, gap = 2, squeeze = 50;
};
struct Slider {
    const char* key;
    const char* title;
    const char* format;
    float min, max, step;
    float Profile::* value;
};

constexpr Slider densitySlider{"trafficDensity", "Traffic density", "%.0f%%", 0, 100, 1, nullptr};
constexpr Slider sliders[]{
    {"throttlePercent", "Throttle", "%.0f%%", 10, 100, 1, &Profile::throttle},
    {"brakePercent", "Brakes", "%.0f%%", 10, 100, 1, &Profile::brake},
    {"centerOfMassLift", "Center of mass lift", "%.2f m", 0, .5f, .01f, &Profile::lift},
    {"cruiseSpeed", "AI cruise", "%.1f m/s", 1, 16, .1f, &Profile::speed},
    {"overtakePercent", "AI overtaking", "%.0f%%", 0, 100, 1, &Profile::passing},
    {"clearance", "AI clearance", "%.1f m", .5f, 6, .1f, &Profile::gap},
    {"squeezePercent", "AI squeeze", "%.0f%%", 0, 100, 1, &Profile::squeeze}
};
Profile profiles[CarModels.count];
float density = 50;
int selected = -1;
bool saveFailed = false;

void Read(const nlohmann::json& obj, const Slider& field, float& value) {
    auto it = obj.find(field.key);
    if (it != obj.end() && it->is_number())
        value = std::clamp(it->get<float>(), field.min, field.max);
}

void Save() {
    nlohmann::json data;
    data[densitySlider.key] = density;
    for (int i = 0; i < CarModels.count; ++i) {
        auto& obj = data["vehicles"][CarModels.labels[i].data()];
        for (auto& field : sliders)
            obj[field.key] = std::round((profiles[i].*field.value) * 100) / 100.0;
    }
    auto text = data.dump(2) + "\n";
    saveFailed = !SaveFileText(Lil::Assets::AssetPath("gameplay.json").c_str(), text.data());
}

void Pick(Vector2 mouse, Rectangle view, Camera camera, Car& player, const std::vector<Car*>& traffic) {
    if (!CheckCollisionPointRec(mouse, view)) return;
    const Ray ray = GetScreenToWorldRayEx({mouse.x-view.x, mouse.y-view.y}, camera, view.width, view.height);
    selected = -1;
    float nearest = INFINITY;
    auto test = [&](const Car& car) {
        const auto hit = car.Raycast(ray);
        if (hit.hit && hit.distance < nearest) {
            selected = car.m_model;
            nearest = hit.distance;
        }
    };
    test(player);
    for (auto* car : traffic) test(*car);
}
}

float Density() { return density; }

void Load() {
    const auto path = Lil::Assets::AssetPath("gameplay.json");
    char* text = LoadFileText(path.c_str());
    if (!text) return;
    const auto data = nlohmann::json::parse(text, nullptr, false);
    UnloadFileText(text);
    Read(data, densitySlider, density);
    if (!data.contains("vehicles")) return;
    const auto& vehicles = data["vehicles"];
    for (int i = 0; i < CarModels.count; ++i) {
        auto obj = vehicles.find(CarModels.labels[i].data());
        if (obj == vehicles.end()) continue;
        for (auto& field : sliders) Read(*obj, field, profiles[i].*field.value);
    }
}

void Apply(Car& car) {
    const auto& p = profiles[car.m_model];
    car.m_cruise_speed = p.speed;
    car.m_overtakes = car.m_overtakeRoll < p.passing;
    car.m_clearance = p.gap;
    car.m_squeeze = p.squeeze / 100;
    car.m_massLift = p.lift;
    car.m_throttleScale = p.throttle / 100;
    car.m_brakeScale = p.brake / 100;
}

void Draw(Rectangle viewport, Camera camera, Car& player, const std::vector<Car*>& traffic) {
    static bool visible = true;
    static float* dragging = nullptr;
    if (IsKeyPressed(KEY_F2)) visible = !visible;
    if (dragging && (!IsMouseButtonDown(MOUSE_LEFT_BUTTON) || !visible || IsCursorHidden())) {
        Save();
        dragging = nullptr;
    }
    if (!visible) return;

    const auto mouse = GetMousePosition();
    const bool pressed = !IsCursorHidden() && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    // Keep the expanded panel on screen and the road visible beside it.
    constexpr float expanded = 130 + 44 * std::size(sliders);
    const float targetScale = std::max(1.5f, GetScreenHeight() / 540.f);
    const float scale = std::min({targetScale, (GetScreenHeight() - 24) / (expanded + 24),
                                  (GetScreenWidth() - 12) / 700.f});
    const float height = selected < 0 ? 124 : expanded;
    const Rectangle panel{12, 12, 280*scale, (height + (saveFailed ? 24 : 0))*scale};
    if (pressed && !CheckCollisionPointRec(mouse, panel)) {
        Pick(mouse, viewport, camera, player, traffic);
        return;
    }

    constexpr Color accent{84, 226, 195, 255};
    DrawRectangleRounded(panel, .09f, 6, {16, 23, 36, 235});
    BeginMode2D({{12,12}, {}, 0, scale});
    DrawText("GAMEPLAY", 16, 14, 18, accent);
    DrawText("F2  Hide", 196, 16, 16, LIGHTGRAY);
    auto slider = [&](const Slider& field, float& value, int y) {
        const Vector2 local{(mouse.x-12)/scale, (mouse.y-12)/scale};
        const bool hover = CheckCollisionPointRec(local, {10, float(y+15), 260, 28});
        if (pressed && hover) dragging = &value;
        const float span = field.max - field.min;
        if (dragging == &value) {
            const float t = std::clamp((local.x-16)/248, 0.f, 1.f);
            value = std::clamp(field.min + std::round(t*span/field.step)*field.step, field.min, field.max);
            if (field.value) {
                if (player.m_model == selected) Apply(player);
                for (auto* car : traffic) if (car->m_model == selected) Apply(*car);
            }
        }
        DrawText(field.title, 16, y, 16, RAYWHITE);
        const char* label = TextFormat(field.format, value);
        DrawText(label, 264-MeasureText(label, 16), y, 16, accent);
        const float width = 248*(value-field.min)/span;
        DrawRectangle(16, y+27, 248, 4, {73, 86, 107, 255});
        DrawRectangle(16, y+27, width, 4, accent);
        DrawCircle(16+width, y+29, hover || dragging == &value ? 8 : 6, RAYWHITE);
    };
    slider(densitySlider, density, 44);
    DrawLine(16, 89, 264, 89, GRAY);
    if (selected < 0) {
        DrawText("Click a vehicle to tune it", 16, 99, 16, LIGHTGRAY);
    } else {
        DrawText(CarModels.labels[selected].data(), 16, 99, 20, accent);
        int y = 128;
        for (auto& field : sliders) {
            slider(field, profiles[selected].*field.value, y);
            y += 44;
        }
    }
    if (saveFailed) DrawText("Could not save gameplay.json", 16, height-2, 16, ORANGE);
    EndMode2D();
}
}
