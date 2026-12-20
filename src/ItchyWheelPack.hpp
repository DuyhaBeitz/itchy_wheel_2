#pragma once

#include "Assets/Paths.hpp"
#include <nlohmann/json.hpp>
#include <raylib.h>

namespace ItchyWheel {
inline const std::string Root = "itchy_wheel/";

inline const nlohmann::json& Assets() {
    static const auto entries = []() -> nlohmann::json {
        const auto filename = Lil::Assets::AssetPath(Root + "manifest.json");
        char* text = LoadFileText(filename.c_str());
        if (!text) return {};
        auto manifest = nlohmann::json::parse(text, nullptr, false);
        UnloadFileText(text);
        if (!manifest.contains("assets") || !manifest["assets"].is_array()) {
            TraceLog(LOG_WARNING, "Invalid asset manifest: %s", filename.c_str());
            return {};
        }
        return std::move(manifest["assets"]);
    }();
    return entries;
}
}
