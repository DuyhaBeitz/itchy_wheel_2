#pragma once
#include <raylib.h>

namespace CityLook {
struct Outline {
    bool normals = false;
    bool depth = true;
    Color color = BLACK;
};
inline Outline outline;
inline bool pixelize = true;

struct Palette {
    Vector3 sun, shade, sky;
    int lightingLevels, channelLevels;
    float baseRenderBlend = 0.01f;
    float lightThreshold = 0.9f;
    float transitionSize = 0.2f;
};
// Linear RGB from the Sunny material. Zero lighting levels keeps its smoothstep.
inline constexpr Palette day{{1.f,0.886703f,0.184258f}, {0.007117f,0.079073f,0.149553f},
                             {0.283924f,0.557699f,1.f}, 0, 32};
inline constexpr Palette night{{0.22f,0.34f,0.75f}, {0.012f,0.028f,0.085f},
                               {0.008f,0.018f,0.09f}, 4, 24};
inline constexpr float nearDistance = 6.f;
inline constexpr int minPixelRows = 270;
inline constexpr int maxPixelRows = 540;

void Configure();
RenderTexture Init(int width, int height);
void SetPalette(Palette palette);
void Begin(const RenderTexture& scene, const Camera& camera);
void Close(RenderTexture scene);
}
