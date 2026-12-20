#pragma once

#include "BuildingShape.hpp"
#include "ReflAttributes.hpp"
#include <vector>
#include "Component.hpp"
#include "Physics.hpp"
#include "Assets.hpp"
#include "Serialization.hpp"
#include "Reflection.hpp"

// Labels match the GenericFlats directory and manifest color keys.
inline constexpr EnumAttribute BuildingShapes{
    {"Angle", int(BuildingShape::Angle)}, {"AngleInvert", int(BuildingShape::AngleInvert)},
    {"Straight", int(BuildingShape::Straight)}
};
inline constexpr EnumAttribute BuildingColors{
    {"bricks_01", 0}, {"bricks_02", 1}, {"bricks_03", 2},
    {"bricks_04", 3}, {"bricks_05", 4}, {"stone_01", 5}
};

class BuildingGeneratorComponent : public Component {
public:
    bool m_collides = false;
    bool m_preserve = true;
    int m_shape = 0;
    int m_color = 0;
    int m_middle_floor_count = 0;
    // Designs are numbered from 1 within the selected shape and color.
    int m_first_floor_design = 1;
    std::vector<int> m_middle_floor_designs;
    int m_roof_design = 1;

    int m_min_middle_floors = 2;
    int m_max_middle_floors = 4;
    int m_seed = 0; // Seed for the next reroll.

    LIL_REFLECTABLE()
    LIL_SERIALIZABLE()

    BuildingGeneratorComponent();
    BuildingGeneratorComponent(int seed, int shape);
    ~BuildingGeneratorComponent() override;
    BuildingGeneratorComponent(const BuildingGeneratorComponent&) = delete;
    BuildingGeneratorComponent& operator=(const BuildingGeneratorComponent&) = delete;

    virtual void LayoutUpdate() override;
    virtual void Draw() override;
    void DebugDraw() override;
    virtual RayCollision Raycast(Ray ray) const override;

    void Generate();    // rebuilds the floor stack from the current settings

private:
    friend class CityBuilder; // Batches floor instances with the other city models.
    void Randomize(int fixedShape = -1);
    void BuildPieces();
    void SyncCollisions();
    void ClearCollisions();

    std::vector<JPH::BodyID> m_body_ids;

    struct Piece {
        Lil::Assets::Model model_key;
        Transform local;        // relative to this component
    };

    std::vector<Piece> m_pieces;    // derived from the settings, not serialized

    Transform PieceTransform(const Piece& piece) const;
};
LIL_REFLECT_EX(std::vector<int>, bases<>, std_vector_int)
LIL_REFLECT(BuildingGeneratorComponent, bases<Component>,
    field(m_collides),
    field(m_preserve),
    field(m_shape, BuildingShapes),
    field(m_color, BuildingColors),
    field(m_middle_floor_count),
    field(m_first_floor_design),
    field(m_middle_floor_designs, ContainerNoAddAttribute{}, ContainerNoEraseAttribute{}),
    field(m_roof_design),
    field(m_min_middle_floors),
    field(m_max_middle_floors),
    field(m_seed)
)
LIL_SER_BEGIN(BuildingGeneratorComponent)
LIL_SER_BASE(Component)
LIL_SER_FIELD(m_min_middle_floors)
LIL_SER_FIELD(m_max_middle_floors)
LIL_SER_FIELD(m_seed)
if constexpr (std::is_same_v<Archive, cereal::JSONInputArchive>) {
    m_collides = false;
    // Older scenes stored only the bounds and seed.
    if (!ar.getNodeName()) {
        Randomize();
        return;
    }
}
LIL_SER_FIELD(m_preserve)
LIL_SER_FIELD(m_shape)
LIL_SER_FIELD(m_color)
LIL_SER_FIELD(m_middle_floor_count)
LIL_SER_FIELD(m_first_floor_design)
LIL_SER_FIELD(m_middle_floor_designs)
LIL_SER_FIELD(m_roof_design)
if constexpr (std::is_same_v<Archive, cereal::JSONInputArchive>) {
    if (!ar.getNodeName()) return; // Saved before building collisions were added.
}
LIL_SER_FIELD(m_collides)
LIL_SER_END()
