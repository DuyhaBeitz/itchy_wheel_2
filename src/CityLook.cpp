#include "CityLook.hpp"
#include "Assets/Paths.hpp"
#include <rlgl.h>
#include <string>
#include <algorithm>
#include <cmath>
#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#endif

extern "C" void ConfigureToonShadows();
extern "C" void SetToonLighting(Vector3, Vector3, float, Vector3);

namespace CityLook {
static Shader post{};
static int nearBlock, farBlock;
static int depthLoc, projectionLoc, styleLoc, pixelizeLoc, edgeLoc, inkLoc;

void Configure() { ConfigureToonShadows(); }

void SetPalette(Palette palette) {
    SetToonLighting(palette.sun, palette.shade, float(palette.lightingLevels),
                    {palette.baseRenderBlend, palette.lightThreshold, palette.transitionSize});
    SetShaderValue(post, GetShaderLocation(post, "sky"), &palette.sky, SHADER_UNIFORM_VEC3);
    Vector3 style{float(nearBlock), float(palette.channelLevels), float(farBlock)};
    SetShaderValue(post, styleLoc, &style, SHADER_UNIFORM_VEC3);
}

RenderTexture Init(int w, int h) {
    // Anchor the grid at its finest permissible resolution. Every coarser
    // cell covers exactly four finer cells, even at odd viewport heights.
    static_assert(minPixelRows > 0 && maxPixelRows >= minPixelRows);
    farBlock = std::max(2, (h + maxPixelRows - 1) / maxPixelRows);
    nearBlock = farBlock;
    while (nearBlock * 2 <= h / minPixelRows) nearBlock *= 2;
    RenderTexture target{};
    target.id = rlLoadFramebuffer();
    target.texture = {rlLoadTexture(nullptr, w, h, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1),
                      w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    target.depth = {0,w,h,1,19};
#ifdef __EMSCRIPTEN__
    // WebGL 2 depth textures use a sized internal format.
    glGenTextures(1, &target.depth.id);
    glBindTexture(GL_TEXTURE_2D, target.depth.id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
#else
    target.depth.id = rlLoadTextureDepth(w, h, false);
#endif
    rlFramebufferAttach(target.id, target.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    rlFramebufferAttach(target.id, target.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rlFramebufferComplete(target.id)) TraceLog(LOG_ERROR, "City framebuffer incomplete");

    const bool es = rlGetVersion() == RL_OPENGL_ES_30 || rlGetVersion() == RL_OPENGL_ES_20;
    std::string source = es ? "#version 300 es\nprecision highp float;\nprecision highp int;\n" : "#version 330\n";
    const std::string vertex = source + R"(
        in vec3 vertexPosition;
        in vec2 vertexTexCoord;
        uniform mat4 mvp;
        out vec2 fragTexCoord;
        void main() {
            gl_Position = mvp * vec4(vertexPosition, 1.0);
            fragTexCoord = vertexTexCoord;
        }
    )";
    auto* body = LoadFileText(Lil::Assets::AssetPath("shaders/city.frag").c_str());
    if (body) { source += body; UnloadFileText(body); }
    post = LoadShaderFromMemory(vertex.c_str(), source.c_str());
    depthLoc = GetShaderLocation(post, "sceneDepth");
    projectionLoc = GetShaderLocation(post, "projection");
    styleLoc = GetShaderLocation(post, "style");
    pixelizeLoc = GetShaderLocation(post, "pixelize");
    edgeLoc = GetShaderLocation(post, "edgeSettings");
    inkLoc = GetShaderLocation(post, "ink");
    SetPalette(day);
    return target;
}

void Begin(const RenderTexture& scene, const Camera& camera) {
    const Vector4 projection{float(rlGetCullDistanceNear()), float(rlGetCullDistanceFar()),
                             float(camera.projection == CAMERA_ORTHOGRAPHIC), nearDistance};
    const float halfHeight = camera.projection == CAMERA_ORTHOGRAPHIC
        ? camera.fovy * 0.5f : std::tan(camera.fovy * DEG2RAD * 0.5f);
    const Vector3 edge{float(outline.normals), float(outline.depth), 2.f * halfHeight / scene.texture.height};
    const auto ink = ColorNormalize(outline.color);
    BeginShaderMode(post);
    const int enabled = pixelize;
    SetShaderValue(post, pixelizeLoc, &enabled, SHADER_UNIFORM_INT);
    SetShaderValue(post, edgeLoc, &edge, SHADER_UNIFORM_VEC3);
    SetShaderValue(post, inkLoc, &ink, SHADER_UNIFORM_VEC4);
    SetShaderValue(post, projectionLoc, &projection, SHADER_UNIFORM_VEC4);
    SetShaderValueTexture(post, depthLoc, scene.depth);
}

void Close(RenderTexture scene) {
    UnloadShader(post);
    UnloadRenderTexture(scene);
}
}
