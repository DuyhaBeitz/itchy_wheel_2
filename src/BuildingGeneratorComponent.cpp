#include "BuildingGeneratorComponent.hpp"
#include "utils/ColliderHelper.hpp"
#include <LilEngine/LilEngine.hpp>

#include <algorithm>
#include <map>
#include <random>
#include <nlohmann/json.hpp>

namespace {
using Models = std::vector<Lil::Assets::Model>;

struct Floors {
    Models first;
    Models middle;
};

struct BuildingShape {
    std::map<int, Floors> colors;
    Models roofs;
};

using Catalog = std::map<int, BuildingShape>;

void EnsureBrickWrap(const Lil::Assets::Model& key) {
    const auto* model = Lil::Assets::GetModelSettings(key);
    if (!model) return;

    auto& settings = Lil::Assets::TextureSettingsMap();
    for (const auto& material : model->material_settings) {
        const auto& texture = material.albedo.texture_key;
        auto it = settings.find(texture);
        if (it == settings.end() || it->second.wrap == TEXTURE_WRAP_REPEAT) continue;

        // GenericFlats uses 12x12 tiles for the brickwork. Material slots vary by floor.
        const auto* data = Lil::Assets::GetTextureData(texture);
        if (!data || data->width != 12 || data->height != 12) continue;

        it->second.wrap = TEXTURE_WRAP_REPEAT;
        Lil::Assets::ApplyTextureSettings(texture);
    }
}

int OptionValue(const EnumAttribute& options, std::string_view name) {
    for (size_t i = 0; i < options.count; ++i)
        if (options.labels[i] == name) return options.values[i];
    return -1;
}

Catalog LoadCatalog() {
    const std::string pack = "itchy_wheel/";
    const std::string prefix = "Environment/Buildings/GenericFlats/";
    const auto filename = Lil::Assets::AssetPath(pack + "manifest.json");
    char* text = LoadFileText(filename.c_str());
    if (!text) return {};

    const auto manifest = nlohmann::json::parse(text, nullptr, false);
    UnloadFileText(text);
    if (!manifest.contains("assets") || !manifest["assets"].is_array()) {
        TraceLog(LOG_WARNING, "Invalid building manifest: %s", filename.c_str());
        return {};
    }

    Catalog catalog;
    for (const auto& asset : manifest["assets"]) {
        const auto path = asset.value("path", "");
        // The base path identifies the shape and floor type even for renamed variants.
        const auto& source = asset.contains("variant") ? asset["variant"] : asset;
        const auto base = source.value("base", path);
        if (!base.starts_with(prefix)) continue;

        const auto end = base.find('/', prefix.size());
        if (end == std::string::npos) continue;
        const int shape = OptionValue(BuildingShapes, base.substr(prefix.size(), end - prefix.size()));
        if (shape < 0) continue;
        const auto role = base.substr(end + 1, base.find('/', end + 1) - end - 1);
        if (role == "Roofs") {
            catalog[shape].roofs.emplace_back(pack + path);
            continue;
        }

        const int color = OptionValue(BuildingColors, source.value("color", ""));
        if (color < 0) continue;
        auto& floors = catalog[shape].colors[color];
        if (role == "First" || role == "FirstFloor")
            floors.first.emplace_back(pack + path);
        else if (role == "Middle" || role == "MiddleFloor")
            floors.middle.emplace_back(pack + path);
    }

    for (auto& [name, shape] : catalog) {
        std::erase_if(shape.colors, [](const auto& entry) {
            return entry.second.first.empty() || entry.second.middle.empty();
        });
    }
    std::erase_if(catalog, [](const auto& entry) {
        return entry.second.colors.empty() || entry.second.roofs.empty();
    });
    return catalog;
}

const Catalog& GetCatalog() {
    static const Catalog catalog = LoadCatalog();
    return catalog;
}
} // namespace

BuildingGeneratorComponent::BuildingGeneratorComponent()
    : m_seed(static_cast<int>(std::random_device{}() % 100000)) {
    Randomize();
}

void BuildingGeneratorComponent::Randomize() {
    m_preserve = true;
    const auto& catalog = GetCatalog();
    if (catalog.empty()) return;

    std::mt19937 rng(static_cast<uint32_t>(m_seed));
    auto pick = [&](const auto& choices) {
        return std::next(choices.begin(), rng() % choices.size())->first;
    };
    m_shape = pick(catalog);
    const auto& shape = catalog.at(m_shape);
    m_color = pick(shape.colors);
    const auto& floors = shape.colors.at(m_color);
    const int min_floors = std::max(m_min_middle_floors, 0);
    const int max_floors = std::max(m_max_middle_floors, min_floors);
    m_middle_floor_count = min_floors + static_cast<int>(rng() % (max_floors - min_floors + 1u));

    auto design = [&](const Models& choices) { return 1 + static_cast<int>(rng() % choices.size()); };
    m_first_floor_design = design(floors.first);
    m_middle_floor_designs.resize(m_middle_floor_count);
    for (int& floor : m_middle_floor_designs) floor = design(floors.middle);
    m_roof_design = design(shape.roofs);
    m_seed = static_cast<int>(rng() % 100000);
}

BuildingGeneratorComponent::~BuildingGeneratorComponent() {
    ClearCollisions();
}

void BuildingGeneratorComponent::Generate() {
    BuildPieces();
    SyncCollisions();
}

void BuildingGeneratorComponent::BuildPieces() {
    if (!m_preserve) Randomize();
    m_pieces.clear();
    const auto& catalog = GetCatalog();
    if (catalog.empty()) return;

    if (!catalog.contains(m_shape)) m_shape = catalog.begin()->first;
    const auto& shape = catalog.at(m_shape);
    if (!shape.colors.contains(m_color)) m_color = shape.colors.begin()->first;
    const auto& floors = shape.colors.at(m_color);
    m_middle_floor_count = std::max(0, m_middle_floor_count);
    m_middle_floor_designs.resize(m_middle_floor_count, 1);

    float top = 0.0f;
    auto add_piece = [&](const Models& choices, int& design) {
        design = std::clamp(design, 1, static_cast<int>(choices.size()));
        const auto& key = choices[design - 1];
        if (!Lil::Assets::ModelExists(key))
            Lil::Assets::ModelAdd(key, Lil::Assets::AssetPath(key.Key()));
        if (!Lil::Assets::ModelExists(key)) return false;

        // The pivot is the floor's base. Details below it overlap the previous floor.
        m_pieces.push_back({key, {{0.0f, top, 0.0f}, QuaternionIdentity(), {1.0f, 1.0f, 1.0f}}});
        top += Lil::Assets::ModelBounds(key).max.y;
        return true;
    };

    if (!add_piece(floors.first, m_first_floor_design)) return;
    for (int& design : m_middle_floor_designs) {
        if (!add_piece(floors.middle, design)) {
            m_pieces.clear();
            return;
        }
    }
    for (const auto& floor : m_pieces)
        EnsureBrickWrap(floor.model_key);
    if (!add_piece(shape.roofs, m_roof_design)) m_pieces.clear();
}

void BuildingGeneratorComponent::ClearCollisions() {
    if (m_body_ids.empty()) return;
    auto& bodies = Lil::Physics().GetBodyInterface();
    for (const auto id : m_body_ids) {
        bodies.RemoveBody(id);
        bodies.DestroyBody(id);
    }
    m_body_ids.clear();
}

void BuildingGeneratorComponent::SyncCollisions() {
    if (!m_collides || m_pieces.empty()) {
        ClearCollisions();
        return;
    }
    if (!Lil::Physics().GetSystem()) return;
    auto& bodies = Lil::Physics().GetBodyInterface();
    if (m_body_ids.size() != m_pieces.size()) ClearCollisions();

    for (size_t i = 0; i < m_pieces.size(); ++i) {
        const auto& piece = m_pieces[i];
        const auto bounds = Lil::Assets::ModelBounds(piece.model_key);
        const auto transform = PieceTransform(piece);
        const auto center = Vector3Scale(Vector3Add(bounds.min, bounds.max), 0.5f);
        const auto offset = Vector3RotateByQuaternion(Vector3Multiply(center, transform.scale), transform.rotation);
        const auto position = JphVector3(Vector3Add(transform.translation, offset));
        const auto rotation = JphQuat(transform.rotation);
        const auto half = (JphVector3(Vector3Subtract(bounds.max, bounds.min)) * JphVector3(transform.scale)).Abs() * 0.5f;
        if (half.ReduceMin() <= 0.0f) {
            ClearCollisions();
            return;
        }

        // Layout runs every frame. Reuse bodies and only replace boxes that changed size.
        if (i < m_body_ids.size()) {
            const auto id = m_body_ids[i];
            const auto shape = bodies.GetShape(id);
            if (static_cast<const JPH::BoxShape*>(shape.GetPtr())->GetHalfExtent() != half)
                bodies.SetShape(id, new JPH::BoxShape(half, 0.0f), false, JPH::EActivation::DontActivate);
            bodies.SetPositionAndRotationWhenChanged(id, position, rotation, JPH::EActivation::DontActivate);
        } else {
            JPH::BodyCreationSettings settings(new JPH::BoxShape(half, 0.0f), position, rotation,
                                               JPH::EMotionType::Static, JPH::Layers::NON_MOVING);
            const auto id = bodies.CreateAndAddBody(settings, JPH::EActivation::DontActivate);
            if (id.IsInvalid()) {
                ClearCollisions();
                return;
            }
            m_body_ids.push_back(id);
        }
    }
}

void BuildingGeneratorComponent::LayoutUpdate() {
    Generate();
}

Transform BuildingGeneratorComponent::PieceTransform(const Piece& piece) const {
    // CHECK: m_transform is assumed to be this component's world transform from GameObject
    return ApplyLocalTransform(m_transform, piece.local);
}

void BuildingGeneratorComponent::Draw() {
    if (m_pieces.empty()) Generate();

    for (const Piece& piece : m_pieces) {
        const Transform t = PieceTransform(piece);
        Lil::Assets::ModelDraw(piece.model_key, t.translation, t.rotation, t.scale);
    }
}

void BuildingGeneratorComponent::DebugDraw() {
    Component::DebugDraw();
    for (const auto id : m_body_ids)
        DrawDebugPhysicsBody(id);
}

RayCollision BuildingGeneratorComponent::Raycast(Ray ray) const {
    RayCollision closest = {};

    for (const Piece& piece : m_pieces) {
        const RayCollision hit = Lil::Assets::ModelRaycast(piece.model_key, ray, PieceTransform(piece));
        if (hit.hit && (!closest.hit || hit.distance < closest.distance))
            closest = hit;
    }
    return closest;
}
