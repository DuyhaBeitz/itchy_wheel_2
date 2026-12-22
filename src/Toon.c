#define LIL3D_IMPLEMENTATION
#include "toon_lil3d.h"

void ConfigureToonShadows(void) {
    LIL3D_SetHint(LIL3D_HINT_SHADOW_FILTER, 0);
}

void SetToonLighting(Vector3 sun, Vector3 shade, float levels, Vector3 curve) {
    Shader shaders[] = {lil3d_ctx.lit.shader, lil3d_ctx.litInst.shader};
    for (int i = 0; i < 2; ++i) {
        Shader s = shaders[i];
        if (!s.id) continue;
        SetShaderValue(s, GetShaderLocation(s, "toonSun"), &sun, SHADER_UNIFORM_VEC3);
        SetShaderValue(s, GetShaderLocation(s, "toonShade"), &shade, SHADER_UNIFORM_VEC3);
        SetShaderValue(s, GetShaderLocation(s, "toonLevels"), &levels, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s, GetShaderLocation(s, "toonCurve"), &curve, SHADER_UNIFORM_VEC3);
    }
}
