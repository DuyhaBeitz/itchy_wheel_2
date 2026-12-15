#pragma once

#include <list>
#include <random>
#include <vector>
#include "Component.hpp"
#include "Assets.hpp"
#include "Serialization.hpp"
#include "Reflection.hpp"

// Stacks a first floor, a random number of middle floors and a roof.
// The same seed and settings always give the same building.
class BuildingGeneratorComponent : public Component {
public:
    std::list<Lil::Assets::Model> m_first_floor_keys;
    std::list<Lil::Assets::Model> m_middle_floor_keys;
    std::list<Lil::Assets::Model> m_roof_keys;

    int m_min_middle_floors = 2;
    int m_max_middle_floors = 4;
    int m_seed = static_cast<int>(std::random_device{}() % 100000); // change to reroll

public:
    LIL_REFLECTABLE()
    LIL_SERIALIZABLE()

    BuildingGeneratorComponent() = default;
    virtual ~BuildingGeneratorComponent() = default;

    virtual void LayoutUpdate() override;
    virtual void Draw() override;
    virtual RayCollision Raycast(Ray ray) const override;

    void Generate();    // rebuilds the floor stack from the current settings

private:
    struct Piece {
        Lil::Assets::Model model_key;
        Transform local;        // relative to this component
    };

    std::vector<Piece> m_pieces;    // derived from the settings, not serialized

    Transform PieceTransform(const Piece& piece) const;
};
LIL_REFLECT_EX(std::list<Lil::Assets::Model>, bases<>, std_list_Lil_Assets_Model)
LIL_REFLECT(BuildingGeneratorComponent, bases<Component>,
    field(m_first_floor_keys),
    field(m_middle_floor_keys),
    field(m_roof_keys),
    field(m_min_middle_floors),
    field(m_max_middle_floors),
    field(m_seed)
)
LIL_SER_BEGIN(BuildingGeneratorComponent)
LIL_SER_BASE(Component)
LIL_SER_FIELD(m_first_floor_keys)
LIL_SER_FIELD(m_middle_floor_keys)
LIL_SER_FIELD(m_roof_keys)
LIL_SER_FIELD(m_min_middle_floors)
LIL_SER_FIELD(m_max_middle_floors)
LIL_SER_FIELD(m_seed)
LIL_SER_END()