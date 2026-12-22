#include "CityLayout.hpp"
#include "CityShadow.hpp"
#include <raymath.h>
#include <cstdlib>
#include <cstdio>
#include <set>

namespace {
using namespace City;
void Check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

Layout Map(std::initializer_list<Cell> pixels) {
    Image image = GenImageColor(9, 9, WHITE);
    for (auto p : pixels) ImageDrawPixel(&image, p.x, p.z, BLACK);
    Layout layout(image);
    UnloadImage(image);
    return layout;
}

void CheckShadowCasters() {
    const Vector3 roof{0, 21, -13};
    const Vector3 sun{0, -1, 1};
    // This roof casts onto z=8 while the camera drives toward that point.
    for (int i = 0; i <= 60; ++i) {
        const Vector3 eye{0, 3, i * 0.1f};
        const auto box = ShadowBox::Directional(eye, {0,0,1}, sun, 40);
        Check(box.Intersects(roof, 1), "Offscreen caster dropped during camera motion");
        Check(!box.Intersects({100,22,-14}, 1), "Distant caster retained");
    }
    const auto vertical = ShadowBox::Directional({0,0,0}, {0,0,1}, {0,-1,0}, 40);
    Check(vertical.Intersects({42,0,20}, 3), "Caster radius at shadow boundary");
    Check(!vertical.Intersects({50,0,20}, 3), "Vertical sun bounds");
}

void CheckCorners() {
    const Cell p{4,4};
    for (int d = 0; d < 4; ++d) {
        const auto a = Steps[d], b = Steps[(d+1)%4];
        auto map = Map({p, p+a, p+a*2, p+b, p+b*2});
        const auto tile = map.RoadTile(p);
        Check(tile.junction == Junction::Bend && tile.turns == d, "Bend rotation");
        Check(map.EndCap(p+a*2) == (d+1)%4, "Dead end rotation");
        std::set<std::pair<int,int>> occupied;
        auto reserve = [&](Cell cell) {
            Check(occupied.emplace(cell.x,cell.z).second, "Overlapping buildings");
            for (int x = -1; x <= 1; ++x)
                for (int z = -1; z <= 1; ++z)
                    Check(!map.IsRoad(cell+Cell{x,z}), "Missing setback");
        };
        int inner = 0, outer = 0, straight = 0;
        for (const auto& lot : map.Buildings()) {
            reserve(lot.pivot);
            const auto face = Steps[lot.turns];
            if (lot.shape == BuildingShape::Angle) {
                ++inner;
                Check(lot.turns == (d+3)%4, "Convex facing");
            } else if (lot.shape == BuildingShape::AngleInvert) {
                ++outer;
                Check(lot.turns == (d+1)%4, "Concave facing");
                const auto back = lot.pivot + Steps[(lot.turns+1)%4];
                reserve(back);
                reserve(back+face);
            } else {
                ++straight;
                Check(map.IsRoad(lot.pivot+face*2), "Street facing");
            }
        }
        Check(inner == 1 && outer == 1 && straight > 0, "Missing building types");
        const auto tee = Map({p, p+a, p+b, p+a*(-1)}).RoadTile(p);
        Check(tee.junction == Junction::Tee && tee.turns == d, "T-junction rotation");
    }
}

void CheckLanes() {
    const auto map = Map({{0,1},{1,1},{2,1},{1,0},{1,2}});
    Check(map.RoadTile({1,1}).junction == Junction::Cross, "Crossing");
    Check(map.EndCap({0,1}) == -1, "Open edge");
    const Vector3 east{1,0,0}, south{0,0,1};
    auto lane = [&](float x, float z, Road::Side side, float offset, Vector3 exit = {}) {
        return map.Sample({x, 5, z}, side, offset, east, exit);
    };
    Check(!lane(0,0,Road::Left,0).valid && !lane(-8,8,Road::Right,0).valid, "Off-road query");
    Check(Vector3Equals(lane(1,8,Road::Left,0).point,{1,Surface,6}), "Left lane");
    Check(Vector3Equals(lane(1,8,Road::Right,0).point,{1,Surface,10}), "Right lane");
    Check(Vector3Equals(map.Sample({1,0,10},Road::Right,-2,{},{}).tangent,east), "Overtaking direction");
    Check(Vector3Equals(lane(1,10,Road::Right,-2).point,{1,Surface,8}), "Centerline offset");
    Check(Vector3Equals(lane(8,10,Road::Right,0).tangent,east), "Straight through crossing");
    const auto turn = lane(6,10,Road::Right,0,south);
    Check(Vector3Equals(turn.tangent,Vector3Normalize({1,0,1})), "Turn tangent");
    Check(Vector3Equals(lane(4,10,Road::Right,0,south).tangent,east), "Turn entrance");
    const auto end = map.Sample({6,0,11.9999f},Road::Right,0,south,south);
    Check(Vector3Distance(end.tangent,south)<0.001f && std::abs(end.point.x-6)<0.001f, "Turn exit");
    Check(Map({}).Buildings().empty(), "Empty map");
}
}

int main() {
    CheckShadowCasters();
    CheckCorners();
    CheckLanes();
}
