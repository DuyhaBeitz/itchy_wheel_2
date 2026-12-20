#pragma once

#include "Components/InstancedModelComponent.hpp"
#include <lil3d/lil3d.h>
#include <algorithm>
#include <limits>

// The SDK's InstanceBuffer::Draw resolves the CPU model through this backend
// function. Borrow the same model and its live materials, never edit the asset.
namespace Lil::Backend {
LIL3D_Model* GetRaylibModel(const Assets::Model& key);
}

// A Blockbench building can have over 100 separate cuboids. LIL3D submits
// one draw per mesh even when the model is instanced. For static, indexed
// city meshes, join cuboids sharing a material once, before instancing.
class CityModel {
    InstancedModelComponent original;
    std::vector<LIL3D_Mesh> merged;
    std::vector<int> materials;
    std::vector<Matrix> transforms;

    void Merge(const LIL3D_Model& source) {
        if (source.skeleton.boneCount || source.meshCount <= source.materialCount ||
            !source.meshMaterials) return;

        std::vector<Mesh> groups(source.materialCount);
        for (int i = 0; i < source.meshCount; ++i) {
            const Mesh& m = source.meshes[i].mesh;
            if (!m.indices || !m.vertices || !m.normals || !m.texcoords ||
                m.colors || m.tangents || m.texcoords2 || m.boneCount) return;
            if (source.meshMaterials[i] < 0 || source.meshMaterials[i] >= source.materialCount) return;
            auto& group = groups[source.meshMaterials[i]];
            group.vertexCount += m.vertexCount;
            group.triangleCount += m.triangleCount;
            if (group.vertexCount > std::numeric_limits<unsigned short>::max()) return;
        }

        merged.reserve(groups.size());
        materials.reserve(groups.size());
        for (auto& group : groups) {
            if (!group.vertexCount) continue;
            group.vertices = static_cast<float*>(MemAlloc(group.vertexCount * 3 * sizeof(float)));
            group.normals = static_cast<float*>(MemAlloc(group.vertexCount * 3 * sizeof(float)));
            group.texcoords = static_cast<float*>(MemAlloc(group.vertexCount * 2 * sizeof(float)));
            group.indices = static_cast<unsigned short*>(MemAlloc(group.triangleCount * 3 * sizeof(unsigned short)));
            if (!group.vertices || !group.normals || !group.texcoords || !group.indices) {
                for (const auto& allocated : groups) UnloadMesh(allocated);
                return;
            }
            group.vertexCount = group.triangleCount = 0;
        }
        for (int i = 0; i < source.meshCount; ++i) {
            const Mesh& m = source.meshes[i].mesh;
            auto& group = groups[source.meshMaterials[i]];
            const int base = group.vertexCount;
            std::copy_n(m.vertices, m.vertexCount * 3, group.vertices + base * 3);
            std::copy_n(m.normals, m.vertexCount * 3, group.normals + base * 3);
            std::copy_n(m.texcoords, m.vertexCount * 2, group.texcoords + base * 2);
            for (int j = 0; j < m.triangleCount * 3; ++j)
                group.indices[group.triangleCount * 3 + j] = base + m.indices[j];
            group.vertexCount += m.vertexCount;
            group.triangleCount += m.triangleCount;
        }
        for (int i = 0; i < source.materialCount; ++i) {
            if (!groups[i].vertexCount) continue;
            merged.push_back(LIL3D_LoadMesh(groups[i]));
            materials.push_back(i);
        }
    }

public:
    explicit CityModel(const Lil::Assets::Model& key) {
        original.m_model_key = key;
        if (const auto* source = Lil::Backend::GetRaylibModel(key)) Merge(*source);
    }
    CityModel(const CityModel&) = delete;
    CityModel& operator=(const CityModel&) = delete;
    ~CityModel() {
        for (auto mesh : merged) LIL3D_UnloadMesh(mesh);
    }

    void Reset() {
        original.m_infos.clear();
        transforms.clear();
    }

    void Add(const Transform& t) {
        if (merged.empty()) {
            original.m_infos.emplace_back(t.translation, t.rotation, t.scale, WHITE);
            return;
        }
        const auto scale = MatrixScale(t.scale.x, t.scale.y, t.scale.z);
        auto matrix = MatrixMultiply(scale, QuaternionToMatrix(t.rotation));
        matrix.m12 = t.translation.x;
        matrix.m13 = t.translation.y;
        matrix.m14 = t.translation.z;
        transforms.push_back(matrix);
    }

    void Draw(bool changed) {
        if (merged.empty()) {
            if (original.m_infos.empty()) return;
            if (changed) original.Update();
            original.Draw();
            return;
        }
        if (transforms.empty()) return;
        const auto* source = Lil::Backend::GetRaylibModel(original.m_model_key);
        if (!source) return;
        auto model = *source;
        model.meshes = merged.data();
        model.meshMaterials = materials.data();
        model.meshCount = static_cast<int>(merged.size());
        const int count = static_cast<int>(transforms.size());
        LIL3D_DrawModelInstanced(model, {transforms.data(), count}, count);
    }
};
