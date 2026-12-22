// PPI_ToonSunny has both scene color and stored base color available.
// Reconstruct their luminance ratio directly in the forward lighting pass.
// Match the exposed scene input of the UE post-process material.
vec3 rendered = 1.85 * (base * (uAmbient.rgb + lightSum) + uEmission.rgb);
vec3 luma = vec3(0.30, 0.59, 0.11);
float ratio = clamp(dot(rendered, luma) / max(dot(base, luma), 0.00001), 0.0, 1.0);
float halfWidth = max(0.0001, toonCurve.z * 0.5);
float light = smoothstep(toonCurve.y - halfWidth, toonCurve.y + halfWidth, ratio);
if (toonLevels >= 2.0) {
    float steps = toonLevels - 1.0;
    light = floor(light * steps + 0.5) / steps;
}
vec3 color = (base + rendered * toonCurve.x) * mix(toonShade, toonSun, light);
// Approximate the filmic shoulder and display conversion after the UE material.
vec3 x = color * 1.6;
vec3 mapped = (x * (2.51*x + 0.03)) / (x * (2.43*x + 0.59) + 0.14);
gl_FragColor = vec4(sqrt(clamp(mapped, 0.0, 1.0)), albedo.a);
