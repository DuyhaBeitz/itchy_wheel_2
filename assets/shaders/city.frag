in vec2 fragTexCoord;
uniform sampler2D texture0;
uniform highp sampler2D sceneDepth;
uniform vec4 projection; // near, far, orthographic, first distance split
uniform vec3 sky;
uniform vec3 style;      // near block width, channel levels, far block width
uniform bool pixelize;
uniform vec3 edgeSettings; // normal toggle, depth toggle, view units per pixel at unit depth
uniform vec4 ink;
out vec4 finalColor;

float distanceAt(ivec2 p) {
    float z = texelFetch(sceneDepth, p, 0).r;
    float n = projection.x, f = projection.y;
    return projection.z > 0.5 ? mix(n, f, z) : n*f / (f - z*(f-n));
}

// Reconstruct view-space geometry from the opaque depth buffer. Use the
// same pixel grid as the color pass so outlines stay aligned with the art.
vec3 viewPoint(ivec2 p, ivec2 size, float z) {
    float scale = edgeSettings.z * (projection.z > 0.5 ? 1.0 : z);
    return vec3((vec2(p) + 0.5 - 0.5 * vec2(size)) * scale, -z);
}

bool isEdge(ivec2 p, ivec2 pixel, ivec2 size, int block) {
    float z = distanceAt(p);
    if (z >= projection.y * 0.99) return false;
    // Keep the color grid fixed. Near strokes can span two cells, while
    // distant strokes occupy only the edge-facing pixel of their cell.
    float distanceScale = 1.0 - smoothstep(4.0, 22.0, z);
    int width = int(round(mix(1.0, 1.5 * style.x, distanceScale)));
    int reach = max(width, block);
    ivec2 local = pixel % block;
    ivec4 inset = ivec4(local.x, block-1-local.x, local.y, block-1-local.y);
    bvec4 stroke = lessThan(inset, ivec4(width));
    ivec2 dx = ivec2(reach, 0), dy = ivec2(0, reach);
    ivec2 l = max(p-dx, ivec2(0)), r = min(p+dx, size-1);
    ivec2 b = max(p-dy, ivec2(0)), t = min(p+dy, size-1);
    vec4 depths = vec4(distanceAt(l), distanceAt(r), distanceAt(b), distanceAt(t));
    float footprint = float(reach) * edgeSettings.z * (projection.z > 0.5 ? 1.0 : z);
    float limit = max(0.055, 5.0 * footprint);
    // Draw silhouettes on the nearer surface only. Opposing samples cancel
    // the slope of receding surfaces such as the road.
    vec4 diff = depths - z;
    if (edgeSettings.y > 0.5) {
        if (diff.x + diff.y > limit && (diff.x > diff.y ? stroke.x : stroke.y)) return true;
        if (diff.z + diff.w > limit && (diff.z > diff.w ? stroke.z : stroke.w)) return true;
    }
    if (edgeSettings.x < 0.5 || any(greaterThan(abs(diff), vec4(limit)))) return false;
    if (l.x == p.x || r.x == p.x || b.y == p.y || t.y == p.y) return false;

    vec3 center = viewPoint(p, size, z);
    vec3 left = center - viewPoint(l, size, depths.x);
    vec3 right = viewPoint(r, size, depths.y) - center;
    vec3 down = center - viewPoint(b, size, depths.z);
    vec3 up = viewPoint(t, size, depths.w) - center;
    vec3 n0 = normalize(cross(left, down));
    vec3 n1 = normalize(cross(right, up));
    vec3 n2 = normalize(cross(left, up));
    vec3 n3 = normalize(cross(right, down));
    float creaseX = min(dot(n0,n3), dot(n2,n1));
    float creaseY = min(dot(n0,n2), dot(n3,n1));
    // Suppress shallow, sub-pixel creases in distant facades.
    float threshold = mix(0.28, 0.65, distanceScale);
    return (creaseX < threshold && (abs(diff.x) > abs(diff.y) ? stroke.x : stroke.y)) ||
           (creaseY < threshold && (abs(diff.z) > abs(diff.w) ? stroke.z : stroke.w));
}

void main() {
    ivec2 size = textureSize(texture0, 0);
    ivec2 pixel = clamp(ivec2(fragTexCoord * vec2(size)), ivec2(0), size-1);
    int block = pixelize ? int(style.x) : 1;
    float split = projection.w;
    ivec2 sampleAt = pixel;
    // The entire parent square makes the same decision before subdivision.
    for (int i = 0; i < 6; ++i) {
        sampleAt = min((pixel / block) * block + block / 2, size-1);
        if (block <= int(style.z)) break;
        // Favor foreground silhouettes at a depth discontinuity. All probes
        // are tied to the parent cell so it cannot partially subdivide.
        ivec2 lo = (pixel / block) * block;
        ivec2 hi = min(lo + block - 1, size - 1);
        float depth = min(distanceAt(sampleAt), min(distanceAt(lo), distanceAt(hi)));
        depth = min(depth, min(distanceAt(ivec2(lo.x, hi.y)), distanceAt(ivec2(hi.x, lo.y))));
        if (depth < split) break;
        block /= 2;
        split *= 2.0;
    }
    vec3 rgb = texelFetch(texture0, sampleAt, 0).rgb;
    if (texelFetch(sceneDepth, sampleAt, 0).r >= 1.0) rgb = sqrt(sky);
    float levels = max(1.0, style.y - 1.0);
    rgb = floor(rgb * levels + 0.5) / levels;
    if (edgeSettings.x + edgeSettings.y > 0.0 && isEdge(sampleAt, pixel, size, block))
        rgb = mix(rgb, ink.rgb, ink.a);
    finalColor = vec4(rgb, 1.0);
}
