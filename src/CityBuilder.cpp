#include "CityBuilder.hpp"
#include "Car.hpp"
#include <algorithm>
#include "CityShadow.hpp"
#include "Components/LightComponent.hpp"
#include "Render/Texture3D.hpp"
#include <array>
#include "BuildingGeneratorComponent.hpp"
#include "ItchyWheelPack.hpp"
#include "LilEngine.hpp"
#include "CityModel.hpp"
#include "utils/ColliderHelper.hpp"

#include <cmath>
#include <cfloat>
#include <deque>
#include <random>
#include <unordered_map>

// The SDK exports the current BeginView state from Frame.cpp but has no
// public camera accessor. The editor and game both set these before Draw.
namespace Lil::Render {
extern Camera3D* s_camera;
extern RenderTexture2D* s_target;
}

namespace {
using ModelKey = Lil::Assets::Model;

struct StreetSet {
    const char* road;
    const char* curb;
};

constexpr StreetSet streets[] = {
    {"Road_01", "Curb_straight_01"},
    {"U_shape_Crossroad_01", "Curb_angle_U_shape_01"},
    {"T_shape_Crossroad_01", "Curb_angle_T_shape_01"},
    {"X_shape_Crossroad_01", "Curb_angle_X_shape_01"}
};

ModelKey StreetModel(const std::string& name) {
    for (const auto& asset : ItchyWheel::Assets()) {
        if (asset.value("name", "") != name) continue;
        ModelKey key(ItchyWheel::Root + asset.at("path").get<std::string>());
        if (!Lil::Assets::ModelExists(key))
            Lil::Assets::ModelAdd(key, Lil::Assets::AssetPath(key.Key()));
        if (Lil::Assets::ModelExists(key)) return key;
        break;
    }
    TraceLog(LOG_WARNING, "Missing city model: %s", name.c_str());
    return {};
}

Transform Placement(City::Cell p, int turns, float y = 0) {
    auto pos = p.Center();
    pos.y = y;
    return {pos, QuaternionFromAxisAngle({0,1,0}, -turns * PI / 2), {1,1,1}};
}

Vector3 ToLocalVector(const Transform& t, Vector3 v) {
    return Vector3Divide(Vector3RotateByQuaternion(v, QuaternionInvert(t.rotation)), t.scale);
}

Vector3 ToWorldVector(const Transform& t, Vector3 v) {
    return Vector3RotateByQuaternion(Vector3Multiply(v, t.scale), t.rotation);
}

bool HasScale(const Transform& t) {
    return t.scale.x != 0 && t.scale.y != 0 && t.scale.z != 0;
}

// The renderer skips per-instance frustum tests. Test the model bounds here
// and keep the camera and light visibility tests separate.
struct View {
    Camera3D camera{};
    float aspect = 0;
    Vector3 forward{}, right{}, up{};
    float halfX = 0, halfY = 0, marginX = 0, marginY = 0;

    bool Update() {
        using namespace Lil::Render;
        if (!s_camera) return false;
        const auto& c = *s_camera;
        const int w = s_target ? s_target->texture.width : GetRenderWidth();
        const int h = s_target ? s_target->texture.height : GetRenderHeight();
        const float ratio = h > 0 ? float(w) / h : 1;
        if (ratio == aspect && c.projection == camera.projection && c.fovy == camera.fovy &&
            Vector3Equals(c.position, camera.position) && Vector3Equals(c.target, camera.target) &&
            Vector3Equals(c.up, camera.up)) return false;
        camera = c;
        aspect = ratio;
        forward = Vector3Normalize(Vector3Subtract(c.target, c.position));
        right = Vector3Normalize(Vector3CrossProduct(forward, c.up));
        up = Vector3CrossProduct(right, forward);
        const bool perspective = c.projection == CAMERA_PERSPECTIVE;
        halfY = perspective ? std::tan(c.fovy * DEG2RAD / 2) : c.fovy / 2;
        halfX = halfY * aspect;
        marginX = perspective ? std::sqrt(1 + halfX * halfX) : 1;
        marginY = perspective ? std::sqrt(1 + halfY * halfY) : 1;
        return true;
    }

    std::vector<City::ShadowBox> shadows;

    bool UpdateShadows() {
        bool changed = false;
        size_t count = 0;
        for (const auto& [id, component] : Lil::World().Components()) {
            const auto* light = dynamic_cast<const LightComponent*>(component.get());
            if (!light || !light->m_enabled || !light->m_cast_shadows ||
                light->m_type != int(Lil::Render::LightType::Directional)) continue;
            const auto direction = Vector3RotateByQuaternion({0,-1,0}, light->GetRotation());
            const auto box = City::ShadowBox::Directional(camera.position, forward, direction, light->m_range);
            if (count == shadows.size()) {
                shadows.push_back(box);
                changed = true;
            } else {
                auto& previous = shadows[count];
                if (previous.range != box.range || !Vector3Equals(previous.center, box.center) ||
                    !Vector3Equals(previous.direction, box.direction)) {
                    previous = box;
                    changed = true;
                }
            }
            ++count;
        }
        if (count < shadows.size()) {
            shadows.resize(count);
            changed = true;
        }
        return changed;
    }

    bool CastsShadow(Vector3 center, float radius) const {
        for (const auto& box : shadows)
            if (box.Intersects(center, radius)) return true;
        return false;
    }

    bool Visible(Vector3 center, float radius) const {
        if (!aspect) return true;
        const auto delta = Vector3Subtract(center, camera.position);
        const float depth = Vector3DotProduct(forward, delta);
        radius += City::TileSize;
        if (depth < -radius) return false;
        const float factor = camera.projection == CAMERA_PERSPECTIVE ? depth : 1;
        return std::abs(Vector3DotProduct(right, delta)) <= factor * halfX + radius * marginX &&
               std::abs(Vector3DotProduct(up, delta)) <= factor * halfY + radius * marginY;
    }
};

struct Batch {
    struct Item {
        Transform transform;
        Vector3 center;
        float radius;
        bool visible = false, hidden = false;
        float fraction = 1;
    };
    bool modified = false;
    CityModel model;
    std::vector<Item> items;
    BoundingBox bounds{};

    explicit Batch(const ModelKey& key) : model(key), bounds(Lil::Assets::ModelBounds(key)) {}

    void Reset() {
        items.clear();
        model.Reset();
    }

    const Item& Add(Transform t) {
        const auto center = Vector3Scale(Vector3Add(bounds.min, bounds.max), 0.5f);
        const auto size = Vector3Multiply(Vector3Subtract(bounds.max, bounds.min), t.scale);
        items.push_back({t, Vector3Add(t.translation, ToWorldVector(t, center)), Vector3Length(size) / 2});
        return items.back();
    }

    void Draw(const View& view, bool changed, bool keepCasters = false) {
        if (items.empty()) return;
        bool dirty = modified;
        modified = false;
        if (changed || dirty) {
            for (auto& item : items) {
                const bool visible = !item.hidden && (view.Visible(item.center, item.radius) ||
                    (keepCasters && view.CastsShadow(item.center, item.radius)));
                dirty |= visible != item.visible;
                item.visible = visible;
            }
            if (dirty) {
                model.Reset();
                for (const auto& item : items)
                    if (item.visible) model.Add(item.transform);
            }
        }
        model.Draw(dirty);
    }
};

using Batches = std::unordered_map<ModelKey, Batch>;

struct PlacedBuilding {
    BuildingGeneratorComponent building;
    float radius = 0;

    std::vector<size_t> indices;
    BoundingBox box{};
    float height = 0, goal = 0;

    PlacedBuilding(int seed, City::Lot lot) : building(seed, int(lot.shape)) {
        building.Local() = Placement(lot.pivot, lot.turns, City::Surface);
    }
};
}

struct CityBuilder::Generated {
    Lil::Assets::Texture map;
    unsigned textureId;
    int seed;
    City::Layout layout;
    std::vector<City::Cell> route;
    std::vector<int> order;
    bool fourLanes = false;
    Transform transform = TRANSFORM_EMPTY;
    bool collides = false;
    std::unordered_map<ModelKey, std::vector<Transform>> tiles;
    std::deque<PlacedBuilding> buildings;
    Batches streets, floors;
    View view;
    std::vector<Vector3> lanes;
    std::vector<Ray> sightlines;
    bool cutaways = false, animating = false;
    bool streetsChanged = true, floorsChanged = true;
    JPH::BodyID ground;
    static constexpr double markLifetime = 12;
    struct SkidMark { InstanceInfo instance; double expires; float strength; };
    std::deque<SkidMark> marks;
    struct MarkBatch {
        Lil::Assets::Texture texture;
        std::vector<InstanceInfo> visible;
    };
    std::array<MarkBatch, 8> tread;
    double simulationTime = 0;

    struct Crossing {
        Vector3 center;
        uuids::uuid owner{}, next{};
        float nearest = 0;
    };
    std::unordered_map<int, Crossing> crossings;

    Generated(const CityBuilder& owner, unsigned id, const Image& image)
        : map(owner.m_map), textureId(id), seed(owner.m_seed), layout(image) {}

    int RouteIndex(Vector3 local) const {
        const City::Cell cell{int(std::floor(local.x / City::TileSize + 0.5f)),
                              int(std::floor(local.z / City::TileSize + 0.5f))};
        if (!layout.IsRoad(cell)) return -1;
        return order[cell.z * layout.Width() + cell.x];
    }

    Vector3 Exit(int i) const {
        if (i+1 == int(route.size())) return {0,0,1};
        return Vector3Scale(Vector3Subtract(route[i+1].Center(), route[i].Center()), 1 / City::TileSize);
    }

    void ClearGround() {
        if (ground.IsInvalid()) return;
        auto& bodies = Lil::Physics().GetBodyInterface();
        bodies.RemoveBody(ground);
        bodies.DestroyBody(ground);
        ground = {};
    }
    ~Generated() { ClearGround(); }
};

CityBuilder::CityBuilder() = default;
CityBuilder::~CityBuilder() = default;

void CityBuilder::Generate() {
    m_rebuild = false;
    m_city.reset();
    if (!m_map.IsSet() || !Lil::Assets::TextureExists(m_map)) return;
    const auto* texture = Lil::Assets::GetTextureData(m_map);
    if (!texture) return;
    Image image = LoadImageFromTexture(*texture);
    if (!image.data) return;
    Build(image, texture->id);
}

void CityBuilder::StreamFourLanes(float playerZ) {
    const int first = int(std::floor(playerZ / (8 * City::TileSize))) * 8 - 16;
    if (HasFourLanes() && GetPosition().z == first * City::TileSize) return;
    Image strip = GenImageColor(8, 48, WHITE);
    SetPosition({-3.5f * City::TileSize, 0, first * City::TileSize});
    ImageDrawRectangle(&strip, 3, 0, 2, strip.height, BLACK);
    Build(strip, 0, true);
}

bool CityBuilder::HasFourLanes() const {
    return m_city && m_city->fourLanes;
}

void CityBuilder::StreamRoad(float playerZ) {
    // Move by eight rows. Each turn is clear of the strip boundaries.
    const int first = int(std::floor((playerZ + 16) / (8 * City::TileSize))) * 8 - 16;
    if (m_city && !m_city->route.empty() && GetPosition().z == first * City::TileSize) return;
    SetPosition({-2 * City::TileSize, 0, first * City::TileSize});
    Image strip = GenImageColor(12, 48, WHITE);
    std::vector<City::Cell> route;
    // Alternate between the original street and a seeded parallel street.
    auto column = [&](int row) {
        const int leg = int(std::floor((row + 4) / 16.f));
        if (leg % 2 == 0) return 2;
        return 7 + int(std::mt19937(m_seed + leg)() % 3);
    };
    int x = column(first);
    for (int z = 0; z < strip.height; ++z) {
        const int next = column(first + z + 1);
        for (;;) {
            ImageDrawPixel(&strip, x, z, BLACK);
            route.push_back({x,z});
            if (x == next) break;
            x += next > x ? 1 : -1;
        }
    }
    Build(strip, 0);
    m_city->route = std::move(route);
    m_city->order.resize(m_city->layout.Width() * m_city->layout.Height(), -1);
    for (int i = 0; i < int(m_city->route.size()); ++i) {
        const auto p = m_city->route[i];
        m_city->order[p.z * m_city->layout.Width() + p.x] = i;
    }
}

bool CityBuilder::IsOneWay() const {
    return HasFourLanes() || (m_city && !m_city->route.empty());
}

Vector3 CityBuilder::RoadPoint(float distance) const {
    if (HasFourLanes()) return {0, 0, GetPosition().z + distance};
    const auto& route = m_city->route;
    const float index = std::clamp(distance / City::TileSize, 0.f, float(route.size()-1));
    const int i = std::min(int(index), int(route.size())-2);
    return Vector3Add(GetPosition(), Vector3Lerp(route[i].Center(), route[i+1].Center(), index-i));
}

float CityBuilder::RoadDistance(Vector3 position) const {
    const Vector3 local = Vector3Subtract(position, GetPosition());
    if (HasFourLanes()) return local.z;
    const auto& route = m_city->route;
    const int index = m_city->RouteIndex(local);
    if (index >= 0) {
        const auto delta = Vector3Subtract(local, route[index].Center());
        const auto out = m_city->Exit(index);
        const auto in = index ? m_city->Exit(index-1) : out;
        const float center = index * City::TileSize;
        if (Vector3Equals(in, out)) return center + Vector3DotProduct(delta, out);
        // Map the quarter circle to one tile of progress in both lanes.
        // Nearest straight segments alone would jump at the inside corner.
        constexpr float half = City::TileSize / 2;
        const float angle = std::atan2(half + Vector3DotProduct(delta, in),
                                       half - Vector3DotProduct(delta, out));
        return center - half + angle * (2 * City::TileSize / PI);
    }
    // Cars displaced onto a sidewalk still need a nearby steering reference.
    float best = FLT_MAX, distance = 0;
    for (int i = 1; i < int(route.size()); ++i) {
        const auto a = route[i-1].Center(), b = route[i].Center();
        const auto delta = Vector3Subtract(local, a);
        const auto step = Vector3Scale(Vector3Subtract(b, a), 1 / City::TileSize);
        const float along = std::clamp(Vector3DotProduct(delta, step), 0.f, City::TileSize);
        const float error = Vector3LengthSqr(Vector3Subtract(delta, Vector3Scale(step, along)));
        if (error < best) {
            best = error;
            distance = (i-1) * City::TileSize + along;
        }
    }
    return distance;
}

void CityBuilder::Build(Image image, unsigned textureId, bool fourLanes) {
    m_city = std::make_unique<Generated>(*this, textureId, image);
    m_city->fourLanes = fourLanes;
    UnloadImage(image);

    const auto& layout = m_city->layout;
    std::unordered_map<std::string, ModelKey> models;
    auto tile = [&](const char* name, City::Cell p, int turns) {
        auto [it, added] = models.try_emplace(name);
        if (added) it->second = StreetModel(name);
        if (it->second.IsSet()) m_city->tiles[it->second].push_back(Placement(p, turns));
    };
    for (int z = 0; z < layout.Height(); ++z) {
        for (int x = 0; x < layout.Width(); ++x) {
            City::Cell p{x,z};
            if (!layout.IsRoad(p)) {
                tile("Sidewalk_01", p, 0);
                continue;
            }
            // The neighboring road column is parallel, never a junction.
            const auto [junction, turns] = fourLanes ? City::Tile{City::Junction::Straight, 1}
                                                     : layout.RoadTile(p);
            if (junction == City::Junction::Tee || junction == City::Junction::Cross)
                m_city->crossings.emplace(z * layout.Width() + x, Generated::Crossing{p.Center()});
            for (int dx : {-2, 2})
                for (int dz : {-2, 2})
                    m_city->lanes.push_back(Vector3Add(p.Center(), {float(dx),City::Surface,float(dz)}));
            const auto& set = streets[static_cast<int>(junction)];
            tile(set.road, p, turns);
            if (fourLanes) {
                // One paired curb spans both tiles, leaving the seam clear.
                if (x == 3) {
                    auto curb = Placement(p, 0);
                    curb.translation.x += City::TileSize / 2;
                    curb.scale.x = 2;
                    const auto key = StreetModel(set.curb);
                    if (key.IsSet()) m_city->tiles[key].push_back(curb);
                }
                continue;
            }
            // The straight curb runs along Z while the road markings run along X.
            tile(set.curb, p, turns + (junction == City::Junction::Straight));
            // The T curb supplies a continuous barrier across its closed side.
            if (const int cap = layout.EndCap(p); cap >= 0)
                tile("Curb_angle_T_shape_01", p, cap);
        }
    }

    std::mt19937 rng(m_seed);
    for (const auto& lot : layout.Buildings()) {
        // Keep overlapping buildings identical when the road window moves.
        if (!textureId) {
            const int row = int(GetPosition().z / City::TileSize) + lot.pivot.z;
            rng.seed(m_seed + unsigned(layout.Width()) * row + lot.pivot.x);
        }
        m_city->buildings.emplace_back(rng() & 0x7fffffff, lot);
    }
    UpdateInstances(true);
}

void CityBuilder::UpdateInstances(bool mapChanged) {
    auto& city = *m_city;
    const auto& old = city.transform;
    const bool moved = mapChanged || !Vector3Equals(old.translation, m_transform.translation)
        || !QuaternionEquals(old.rotation, m_transform.rotation) || !Vector3Equals(old.scale, m_transform.scale);
    const bool reroll = city.seed != m_seed;
    const bool physicsChanged = moved || city.collides != m_collides;
    if (!physicsChanged && !reroll) return;

    city.transform = m_transform;
    city.collides = m_collides;
    city.seed = m_seed;

    if (moved) {
        city.marks.clear();
        for (auto& [key, batch] : city.streets) batch.Reset();
        for (const auto& [key, placements] : city.tiles) {
            auto& batch = city.streets.try_emplace(key, key).first->second;
            batch.items.reserve(placements.size());
            for (const auto& local : placements)
                batch.Add(ApplyLocalTransform(m_transform, local));
        }
        city.streetsChanged = true;
    }

    if (moved || reroll) {
        for (auto& [key, batch] : city.floors) batch.Reset();
        city.floorsChanged = true;
    }
    std::mt19937 rng(m_seed);
    for (auto& placed : city.buildings) {
        auto& building = placed.building;
        auto& radius = placed.radius;
        if (moved) building.ApplyParentTransform(m_transform);
        if (reroll) {
            building.m_seed = rng() & 0x7fffffff;
            building.Randomize(building.m_shape);
        }
        if (mapChanged || reroll) building.BuildPieces();
        building.m_collides = m_collides;
        building.SyncCollisions();
        if (moved || reroll) {
            radius = 0;
            placed.indices.clear();
            for (const auto& piece : building.m_pieces) {
                const auto& key = piece.model_key;
                auto& batch = city.floors.try_emplace(key, key).first->second;
                placed.indices.push_back(batch.items.size());
                const auto& item = batch.Add(building.PieceTransform(piece));
                if (placed.indices.size() == 1) {
                    const auto& t = building.Local();
                    const auto a = Vector3Add(t.translation, ToWorldVector(t, batch.bounds.min));
                    const auto b = Vector3Add(t.translation, ToWorldVector(t, batch.bounds.max));
                    placed.box = {Vector3Min(a,b), Vector3Max(a,b)};
                    placed.box.min.y = City::Surface;
                    placed.height = placed.goal = building.m_pieces.back().local.translation.y;
                    placed.box.max.y = City::Surface + placed.height + 3;
                }
                radius = std::max(radius, Vector3Distance(building.GetPosition(), item.center) + item.radius);
            }
        }
    }

    if (!physicsChanged) return;
    city.ClearGround();
    // Road and sidewalk surfaces are coplanar. One slab avoids seams under wheels.
    if (!m_collides || !HasScale(m_transform) || !Lil::Physics().GetSystem()) return;
    const Vector3 half{city.layout.Width() * City::TileSize / 2, City::Surface / 2,
                       city.layout.Height() * City::TileSize / 2};
    const auto center = Vector3Subtract(half, {City::TileSize / 2, 0, City::TileSize / 2});
    const auto position = Vector3Add(m_transform.translation, ToWorldVector(m_transform, center));
    const auto size = JphVector3(Vector3Multiply(m_transform.scale, half)).Abs();
    JPH::BodyCreationSettings settings(new JPH::BoxShape(size, 0), JphVector3(position),
        JphQuat(m_transform.rotation), JPH::EMotionType::Static, JPH::Layers::NON_MOVING);
    city.ground = Lil::Physics().GetBodyInterface().CreateAndAddBody(settings, JPH::EActivation::DontActivate);
}

void CityBuilder::ProcessPopulationRequests() {
    // Creating actors can rehash the world registry. Finish iterating first.
    std::vector<CityBuilder*> requests;
    for (auto& [id, actor] : Lil::World().Actors()) {
        auto* city = dynamic_cast<CityBuilder*>(actor.get());
        if (!city || !city->m_populate_cars) continue;
        city->m_populate_cars = false;
        requests.push_back(city);
    }
    for (auto* city : requests) city->PopulateCars();
}

int CityBuilder::PopulateCars() {
    auto& world = Lil::World();
    if (world.IsSumulationGoing()) {
        TraceLog(LOG_WARNING, "Pause simulation before populating cars");
        return 0;
    }
    LayoutUpdate();
    if (!m_city || !HasScale(m_transform) || m_target_cars <= 0) return 0;

    // The traffic snapshot is empty while editing. Use authored transforms,
    // including parked cars and cars the level designer moved by hand.
    std::vector<Vector3> occupied;
    int existing = 0;
    for (auto& [id, actor] : world.Actors()) {
        if (auto* car = dynamic_cast<Car*>(actor.get())) {
            const auto p = car->GetPosition();
            occupied.push_back(p);
            if (GetLaneAt(p, Road::Right).valid) ++existing;
        }
    }
    if (existing >= m_target_cars) return 0;

    const auto& layout = m_city->layout;
    std::vector<Road::Lane> slots, terminalSlots;
    for (int z = 0; z < layout.Height(); ++z) {
        for (int x = 0; x < layout.Width(); ++x) {
            const City::Cell cell{x,z};
            if (!layout.IsRoad(cell)) continue;
            const auto tile = layout.RoadTile(cell);
            if (tile.junction != City::Junction::Straight) continue;
            const auto axis = City::Steps[tile.turns];
            if (!layout.IsRoad(cell + axis) || !layout.IsRoad(cell + axis * -1)) continue;
            const auto center = Vector3Add(GetPosition(), ToWorldVector(m_transform, cell.Center()));
            for (int sign : {-1, 1}) {
                const auto heading = ToWorldVector(m_transform, (axis * sign).Center());
                const auto lane = GetLaneAt(center, Road::Right, 0, heading);
                if (!lane.valid) continue;
                // Drivers follow the through road at intersections. Favor
                // approaches with a turn available at the end of that road.
                const auto step = axis * sign;
                auto end = cell;
                while (layout.IsRoad(end + step)) end = end + step;
                const City::Cell across{-step.z, step.x};
                const bool canTurn = layout.IsRoad(end + across) || layout.IsRoad(end + across * -1);
                (canTurn ? slots : terminalSlots).push_back(lane);
            }
        }
    }

    std::mt19937 rng(m_traffic_seed);
    std::shuffle(slots.begin(), slots.end(), rng);
    std::shuffle(terminalSlots.begin(), terminalSlots.end(), rng);
    slots.insert(slots.end(), terminalSlots.begin(), terminalSlots.end());
    // Favor passenger cars, with occasional service vehicles and trucks.
    std::discrete_distribution<int> model{25, 25, 12, 5, 15, 4, 6, 2, 4, 2};
    const float minSpeed = std::max(0.f, m_min_cruise_speed);
    std::uniform_real_distribution<float> speed(minSpeed, std::max(minSpeed, m_max_cruise_speed));
    std::bernoulli_distribution overtakes(std::clamp(m_overtake_percent, 0, 100) / 100.0);
    const float spacing = std::max(12.f, m_car_spacing);
    int added = 0;
    for (const auto& slot : slots) {
        if (std::any_of(occupied.begin(), occupied.end(), [&](Vector3 p) {
            const float dx = p.x - slot.point.x, dz = p.z - slot.point.z;
            return dx*dx + dz*dz < spacing*spacing;
        })) continue;
        auto* car = world.CreateActor<Car>();
        car->SetCity(*this);
        car->m_model = model(rng);
        car->m_cruise_speed = speed(rng);
        car->m_overtakes = overtakes(rng);
        car->SetPosition(Vector3Add(slot.point, {0,0.8f,0}));
        car->SetRotation(QuaternionFromAxisAngle({0,1,0}, std::atan2(slot.tangent.x, slot.tangent.z)));
        car->LayoutUpdate();
        occupied.push_back(slot.point);
        if (existing + ++added >= m_target_cars) break;
    }
    TraceLog(LOG_INFO, "City traffic added %d cars (%d of %d placed)", added, existing + added, m_target_cars);
    return added;
}

void CityBuilder::SimulationUpdate(float dt) {
    Actor::SimulationUpdate(dt);
    m_publishTraffic = true;
    if (!m_city) return;
    m_city->simulationTime += dt;
    auto& marks = m_city->marks;
    while (!marks.empty() && marks.front().expires <= m_city->simulationTime)
        marks.pop_front();
}

void CityBuilder::LayoutUpdate() {
    // World runs all actor simulations before any layouts, in both game and editor.
    if (m_publishTraffic) {
        m_traffic.Publish();
        // Resolve all requests together. Hold the grant until the rear clears
        // the junction, even after the driver stops requesting on entry.
        if (m_city && HasScale(m_transform)) {
            for (auto& [key, crossing] : m_city->crossings) {
                const auto* owner = GetCar(crossing.owner);
                bool inside = false;
                if (owner) {
                    auto p = ToLocalVector(m_transform, Vector3Subtract(owner->position, GetPosition()));
                    auto d = Vector3Subtract(p, crossing.center);
                    inside = (std::abs(d.x) - City::TileSize/2) * std::abs(m_transform.scale.x) < owner->halfLength &&
                             (std::abs(d.z) - City::TileSize/2) * std::abs(m_transform.scale.z) < owner->halfLength;
                }
                if (!inside) crossing.owner = crossing.next;
                crossing.next = {};
            }
        }
        m_publishTraffic = false;
    }
    Actor::LayoutUpdate();
    if (m_city && !m_city->textureId) return;
    const auto* texture = m_map.IsSet() && Lil::Assets::TextureExists(m_map)
        ? Lil::Assets::GetTextureData(m_map) : nullptr;
    if (!texture) {
        m_city.reset();
        m_rebuild = false;
        return;
    }
    if (!m_city || m_rebuild || m_city->map != m_map || m_city->textureId != texture->id) {
        Generate();
        return;
    }
    UpdateInstances();
}

Vector3 CityBuilder::CameraFocus() const {
    if (!m_city) return GetPosition();
    const auto& layout = m_city->layout;
    const auto center = Vector3{(layout.Width()-1)*4.f, 0, (layout.Height()-1)*4.f};
    auto best = center;
    float score = FLT_MAX;
    for (int z = 0; z < layout.Height(); ++z) {
        for (int x = 0; x < layout.Width(); ++x) {
            const City::Cell cell{x,z};
            if (!layout.IsRoad(cell)) continue;
            const auto type = layout.RoadTile(cell).junction;
            const bool junction = type == City::Junction::Tee || type == City::Junction::Cross;
            const float cost = Vector3Distance(cell.Center(), center) + (junction ? 0 : 24);
            if (cost < score) {
                score = cost;
                best = cell.Center();
            }
        }
    }
    best.y = City::Surface;
    return Vector3Add(GetPosition(), ToWorldVector(m_transform, best));
}

void CityBuilder::UpdateCutaways(bool changed) {
    auto& city = *m_city;
    const bool active = managementView && city.view.aspect && HasScale(m_transform);
    changed |= active != city.cutaways;
    city.cutaways = active;
    if (!changed && !city.animating) return;

    // Rays start on the road. The first hit on a facade gives the highest
    // roof that still leaves that lane visible from the current perspective.
    if (changed) {
        city.sightlines.clear();
        if (active) {
            const auto eye = ToLocalVector(m_transform, Vector3Subtract(city.view.camera.position, GetPosition()));
            const auto focus = ToLocalVector(m_transform, Vector3Subtract(city.view.camera.target, GetPosition()));
            // Protect the junction and its immediate approaches. Distant lanes
            // behind the skyline should never trigger a cutaway.
            constexpr float radius = 2 * City::TileSize;
            for (auto point : city.lanes) {
                if (Vector3DistanceSqr(point, focus) > radius * radius) continue;
                city.sightlines.push_back({point, Vector3Normalize(Vector3Subtract(eye, point))});
            }
        }
    }
    city.animating = false;
    const float blend = 1.f - std::exp(-18.f * GetFrameTime());
    for (auto& placed : city.buildings) {
        auto& building = placed.building;
        const auto& pieces = building.m_pieces;
        if (pieces.size() < 3) continue;
        const float full = pieces.back().local.translation.y;
        if (changed) {
            placed.goal = full;
            const auto fromFocus = Vector3Subtract(building.GetPosition(), city.view.camera.target);
            const bool foreground = Vector3DotProduct(fromFocus, city.view.forward) < 0;
            if (active && foreground && city.view.Visible(building.GetPosition(), placed.radius)) {
                const auto& roof = city.floors.at(pieces.back().model_key);
                float limit = full;
                for (const auto& ray : city.sightlines) {
                    const auto hit = GetRayCollisionBox(ray, placed.box);
                    if (hit.hit) limit = std::min(limit, hit.point.y - City::Surface - roof.bounds.max.y - 0.35f);
                }
                // Keep the ground floor and as many complete stories as fit.
                placed.goal = pieces[1].local.translation.y;
                for (size_t i = 2; i < pieces.size() && pieces[i].local.translation.y <= limit; ++i)
                    placed.goal = pieces[i].local.translation.y;
            }
        }
        if (placed.height == placed.goal) continue;
        placed.height += (placed.goal - placed.height) * blend;
        if (!active || std::abs(placed.height - placed.goal) < 0.015f) placed.height = placed.goal;
        city.animating |= placed.height != placed.goal;
        for (size_t i = 1; i < pieces.size(); ++i) {
            auto piece = pieces[i];
            auto& batch = city.floors.at(piece.model_key);
            auto& item = batch.items[placed.indices[i]];
            const bool roof = i+1 == pieces.size();
            const float base = piece.local.translation.y;
            const float fraction = roof ? 1.f : std::clamp((placed.height - base) /
                (pieces[i+1].local.translation.y - base), 0.f, 1.f);
            const bool hidden = fraction < 0.001f;
            if (!roof && item.hidden == hidden && (hidden || (fraction == 1 && item.fraction == 1))) continue;
            item.hidden = hidden;
            item.fraction = fraction;
            if (roof) piece.local.translation.y = placed.height;
            else piece.local.scale.y = fraction;
            item.transform = building.PieceTransform(piece);
            const auto center = Vector3Scale(Vector3Add(batch.bounds.min, batch.bounds.max), 0.5f);
            item.center = Vector3Add(item.transform.translation, ToWorldVector(item.transform, center));
            batch.modified = true;
        }
    }
}

void CityBuilder::Draw() {
    Actor::Draw();
    if (!m_city) return;
    auto& city = *m_city;
    const bool viewChanged = city.view.Update();
    const bool shadowsChanged = city.view.UpdateShadows();
    UpdateCutaways(viewChanged || city.floorsChanged);
    for (auto& [key, batch] : city.streets) batch.Draw(city.view, viewChanged || city.streetsChanged);
    for (auto& [key, batch] : city.floors) batch.Draw(city.view, viewChanged || shadowsChanged || city.floorsChanged, true);
    city.streetsChanged = city.floorsChanged = false;
    if (city.marks.empty()) return;
    for (auto& batch : city.tread) batch.visible.clear();
    for (const auto& mark : city.marks) {
        const auto& instance = mark.instance;
        if (!city.view.Visible(instance.position, instance.scale.x)) continue;
        // Density selects a binary texture only. Surviving texels stay opaque.
        const float remaining = float((mark.expires - city.simulationTime) / Generated::markLifetime);
        const float density = mark.strength * remaining;
        constexpr float thresholds[] = {0.04f, 0.09f, 0.15f, 0.2f, 0.3f, 0.5f, 0.7f};
        const size_t stage = std::lower_bound(std::begin(thresholds), std::end(thresholds), density)
                           - std::begin(thresholds);
        city.tread[stage].visible.push_back(instance);
    }
    for (const auto& batch : city.tread)
        if (!batch.visible.empty())
            Lil::Render::DrawTexture3DInstanced(batch.texture, batch.visible);
}

void CityBuilder::DebugDraw() {
    Actor::DebugDraw();
    if (!m_city) return;
    if (!m_city->ground.IsInvalid()) DrawDebugPhysicsBody(m_city->ground);
    if (!m_city->collides) return;
    for (auto& placed : m_city->buildings)
        if (m_city->view.Visible(placed.building.GetPosition(), placed.radius)) placed.building.DebugDraw();
}

RayCollision CityBuilder::Raycast(Ray ray) const {
    auto closest = Actor::Raycast(ray);
    if (!m_city || !HasScale(m_transform)) return closest;
    const auto origin = ToLocalVector(m_transform, Vector3Subtract(ray.position, m_transform.translation));
    const auto direction = ToLocalVector(m_transform, ray.direction);
    if (direction.y != 0) {
        const float distance = (City::Surface - origin.y) / direction.y;
        const auto p = Vector3Add(origin, Vector3Scale(direction, distance));
        const float x = p.x / City::TileSize + 0.5f, z = p.z / City::TileSize + 0.5f;
        if (distance >= 0 && (!closest.hit || distance < closest.distance)
            && x >= 0 && x < m_city->layout.Width() && z >= 0 && z < m_city->layout.Height())
            closest = {true, distance, Vector3Add(ray.position, Vector3Scale(ray.direction, distance)),
                       Vector3RotateByQuaternion({0,1,0}, m_transform.rotation)};
    }
    // Picking includes offscreen geometry. Only query a detailed mesh when
    // the ray intersects its cached bounding sphere before the nearest hit.
    for (const auto& [key, batch] : m_city->floors) {
        for (const auto& item : batch.items) {
            if (item.hidden) continue;
            const auto delta = Vector3Subtract(item.center, ray.position);
            const float along = Vector3DotProduct(delta, ray.direction);
            if (along < -item.radius || (closest.hit && along - item.radius > closest.distance)) continue;
            if (Vector3LengthSqr(delta) - along * along > item.radius * item.radius) continue;
            const auto hit = Lil::Assets::ModelRaycast(key, ray, item.transform);
            if (hit.hit && (!closest.hit || hit.distance < closest.distance)) closest = hit;
        }
    }
    return closest;
}

Road::Lane CityBuilder::GetLaneAt(Vector3 position, Road::Side side, float offset,
                                   Vector3 heading, Vector3 exit) const {
    if (!m_city || !HasScale(m_transform)) return {};
    const auto local = ToLocalVector(m_transform, Vector3Subtract(position, m_transform.translation));
    if (HasFourLanes()) {
        if (!IsStraight(position)) return {};
        const float x = (0.5f - float(side)) * (City::TileSize / 2) - offset;
        return {{x, City::Surface, position.z}, {0,0,1}, true};
    }
    if (IsOneWay()) {
        const int index = m_city->RouteIndex(local);
        if (index < 0) return {};
        // The ordered exit disambiguates both lanes even mid-spin or mid-pass.
        heading = {};
        exit = m_city->Exit(index);
    }
    auto lane = m_city->layout.Sample(local, side, offset,
        ToLocalVector(m_transform, heading), ToLocalVector(m_transform, exit));
    if (!lane.valid) return {};
    lane.point = Vector3Add(m_transform.translation, ToWorldVector(m_transform, lane.point));
    lane.tangent = Vector3Normalize(ToWorldVector(m_transform, lane.tangent));
    return lane;
}

Vector3 CityBuilder::GetDirectionAt(Vector3 position, Road::Side side, float offset,
                                    Vector3 heading, Vector3 exit) const {
    const auto lane = GetLaneAt(position, side, offset, heading, exit);
    if (!lane.valid) return {};
    const auto up = Vector3RotateByQuaternion({0,1,0}, m_transform.rotation);
    const auto right = Vector3Normalize(Vector3CrossProduct(lane.tangent, up));
    const float error = Vector3DotProduct(Vector3Subtract(lane.point, position), right);
    return Vector3Normalize(Vector3Add(lane.tangent, Vector3Scale(right, error / (City::TileSize / 2))));
}

float CityBuilder::JunctionSpeed(const uuids::uuid& id, const Road::Lane& lane, float nose,
                                 float length, float speed, float desired) {
    if (!m_city || m_city->crossings.empty() || desired <= 0) return desired;
    const auto origin = ToLocalVector(m_transform, Vector3Subtract(lane.point, GetPosition()));
    const auto heading = ToLocalVector(m_transform, lane.tangent);
    const bool alongX = std::abs(heading.x) > std::abs(heading.z);
    const float scale = std::abs(alongX ? m_transform.scale.x : m_transform.scale.z);
    const float half = City::TileSize * scale / 2;
    const auto& layout = m_city->layout;
    for (float s = 0; s <= nose + std::max(12.f, speed * 2) + half; s += half) {
        const auto p = Vector3Add(origin, Vector3Scale(heading, s));
        const City::Cell cell{int(std::floor(p.x / City::TileSize + 0.5f)),
                              int(std::floor(p.z / City::TileSize + 0.5f))};
        if (!layout.IsRoad(cell)) break;
        auto it = m_city->crossings.find(cell.z * layout.Width() + cell.x);
        if (it == m_city->crossings.end()) {
            if (layout.RoadTile(cell).junction == City::Junction::Bend) break;
            continue;
        }
        auto& crossing = it->second;
        const auto delta = Vector3Subtract(crossing.center, origin);
        const float distance = alongX ? delta.x / heading.x : delta.z / heading.z;
        const float line = distance - half - nose;
        // Keep a stopped queue out of the intersection. Only check for
        // traffic beyond the far edge, outside the crossing lanes.
        const auto exit = Vector3Add(lane.point, Vector3Scale(lane.tangent, distance + half + length/2 + 1));
        const auto* blocker = GetCarInBox(exit, lane.tangent, length/2, 1.f, id);
        const bool blocked = line > 0 && blocker && blocker->speed < 0.5f;
        if (!blocked && (crossing.next.is_nil() || line < crossing.nearest ||
                         (line == crossing.nearest && id < crossing.next))) {
            crossing.next = id;
            crossing.nearest = line;
        }
        if (line <= 0 || (!blocked && crossing.owner == id)) return desired;
        return std::min(desired, std::max(0.f, (line - 1.5f) * 1.3f));
    }
    return desired;
}

bool CityBuilder::IsStraight(Vector3 position) const {
    if (!m_city || !HasScale(m_transform)) return false;
    const auto p = ToLocalVector(m_transform, Vector3Subtract(position, m_transform.translation));
    const City::Cell cell{int(std::floor(p.x / City::TileSize + 0.5f)), int(std::floor(p.z / City::TileSize + 0.5f))};
    return m_city->layout.IsRoad(cell) && (HasFourLanes() || m_city->layout.RoadTile(cell).junction == City::Junction::Straight);
}

bool CityBuilder::IsRoadContact(JPH::BodyID body, Vector3 position) const {
    if (!m_city || body.IsInvalid() || body != m_city->ground || !HasScale(m_transform)) return false;
    const auto p = ToLocalVector(m_transform, Vector3Subtract(position, m_transform.translation));
    return m_city->layout.IsRoad({int(std::floor(p.x / City::TileSize + 0.5f)),
                                 int(std::floor(p.z / City::TileSize + 0.5f))});
}

size_t CityBuilder::SkidMarkCount() const {
    return m_city ? m_city->marks.size() : 0;
}

void CityBuilder::AddSkidMark(Vector3 from, Vector3 to, float width, float strength) {
    if (!m_city) return;
    auto& city = *m_city;
    if (!city.tread.front().texture.IsSet()) {
        constexpr const char* stages[] = {"0", "01", "02", "03", "1"};
        for (size_t i = 0; i < std::size(stages); ++i) {
            const auto path = ItchyWheel::Root + "Particles/CarDriftMark/CarDriftMark_" + stages[i] + ".png";
            auto& key = city.tread[i + 3].texture;
            key = Lil::Assets::Texture(path);
            if (!Lil::Assets::TextureExists(key))
                Lil::Assets::TextureAdd(key, Lil::Assets::AssetPath(path));
        }
        // The pack ends at 13 opaque pixels out of 36. Thin that last
        // pattern to 7, 3, then 1 pixel, keeping the masks nested.
        const auto& sparse = city.tread[3].texture;
        for (int i = 0; i < 3; ++i) {
            auto& key = city.tread[i].texture;
            key = Lil::Assets::Texture(sparse.Key() + "_dither_" + std::to_string(i));
            if (Lil::Assets::TextureExists(key)) continue;
            Image mask = LoadImage(Lil::Assets::AssetPath(sparse.Key()).c_str());
            if (!mask.data) {
                key = sparse;
                continue;
            }
            ImageFormat(&mask, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            auto* pixels = static_cast<Color*>(mask.data);
            int index = 0;
            for (int p = 0; p < mask.width * mask.height; ++p) {
                if (!pixels[p].a) continue;
                // Permute the 13 tread pixels so gaps open across the whole tile.
                if ((index++ * 5 + 2) % 13 >= (2 << i) - 1) pixels[p] = BLANK;
            }
            auto texture = LoadTextureFromImage(mask);
            UnloadImage(mask);
            Lil::Assets::TextureAdd(key, texture);
        }
    }
    // Lay the XY quad flat on the road, slightly above the surface for depth testing.
    const auto rotation = GetRotation();
    const auto delta = Vector3RotateByQuaternion(Vector3Subtract(to, from), QuaternionInvert(rotation));
    const auto yaw = QuaternionFromAxisAngle({0,1,0}, std::atan2(-delta.z, delta.x));
    const auto flat = QuaternionFromAxisAngle({1,0,0}, -PI/2);
    const auto lift = Vector3RotateByQuaternion({0,0.015f,0}, rotation);
    const InstanceInfo mark(Vector3Add(Vector3Lerp(from, to, 0.5f), lift),
                            QuaternionMultiply(rotation, QuaternionMultiply(yaw, flat)),
                            {Vector3Length(delta) + 0.04f, width, 1}, WHITE);
    if (city.marks.size() >= 1024) city.marks.pop_front();
    city.marks.push_back({mark, city.simulationTime + Generated::markLifetime, strength});
}
