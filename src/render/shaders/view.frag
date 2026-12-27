#version 440
// Shows a clip through a virtual camera. Frames of reference are described in media/SphereModel.h.
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 outColor;

// Must match struct ViewUniforms in ViewUniforms.h.
layout(std140, binding = 1) uniform View {
    mat4 viewToBody;       // camera axes (x right, y forward, z up) to body axes
    mat4 bodyToLens[2];
    vec4 lensFocalCentre[2];  // fx, fy, cx, cy as fractions of the lens picture. Flat clips: [0].zw moves the picture
    vec4 lensK[2];            // k0..k3
    vec4 lensK4Theta[2];      // k4, max theta, x offset and x scale inside the texture
    vec4 yuvR, yuvG, yuvB;    // rows of the YUV to RGB matrix, offset in w
    vec4 frame;               // tan(vertical fov / 2), picture aspect, projection blend (below 0: the whole sphere), seam half width (rad)
    vec4 flatMap;             // flat clips: x and y scale, quarter turns clockwise; w: points a side of `look`, 0 for none
    ivec4 mode;               // x: 0 flat, 1 fisheye pair, 2 equirect, 3 the strip JoinFinder reads
                              // y: 1 when lens 1 has its own textures; z: 1 to use `join`; w: the lens that faces +y
    vec4 join[128];           // JoinFix::step
    mat4 endToBody;           // motion blur: viewToBody when the shutter closes; viewToBody is when it opens
    vec4 end;                 // frame.x and frame.z when it closes; z: how many moments to add up, 0 for a sharp picture;
                              // w: when above 0, each pixel is the mean of this many points a side
    mat4 boxFromBody;         // axes of the box round a shadow, see render/Shadow.h
    vec4 shadow;              // how much of red, green and blue it takes away; w: 1 when there is one
    vec4 shadowReach;         // one over half the width and height of `cover`
};
layout(binding = 2) uniform sampler2D luma0;
layout(binding = 3) uniform sampler2D chroma0;
layout(binding = 4) uniform sampler2D luma1;
layout(binding = 5) uniform sampler2D chroma1;
layout(binding = 6) uniform sampler3D look;  // a Cube
layout(binding = 7) uniform sampler2D cover;  // how much of the sun is hidden

const float PI = 3.14159265358979;

vec3 toRgb(vec3 yuv) {
    vec4 v = vec4(yuv, 1.0);
    return clamp(vec3(dot(yuvR, v), dot(yuvG, v), dot(yuvB, v)), 0.0, 1.0);
}
vec3 fetch0(vec2 uv) { return toRgb(vec3(textureLod(luma0, uv, 0.0).r, textureLod(chroma0, uv, 0.0).rg)); }
vec3 fetch1(vec2 uv) { return toRgb(vec3(textureLod(luma1, uv, 0.0).r, textureLod(chroma1, uv, 0.0).rg)); }

// The first and last points sit in the middle of the texture's outer cells.
vec3 looked(vec3 c) { return flatMap.w > 0.0 ? textureLod(look, (c * (flatMap.w - 1.0) + 0.5) / flatMap.w, 0.0).rgb : c; }

float lensTheta(int i, vec3 body) {
    return acos(clamp((mat3(bodyToLens[i]) * body).z / length(body), -1.0, 1.0));
}

// Directions near the join: x is the angle round it from up to the right, y the angle in front of it.
vec3 fromJoin(vec2 a) { return vec3(cos(a.y) * sin(a.x), sin(a.y), cos(a.y) * cos(a.x)); }

vec3 sampleLens(int i, vec3 body) {
    vec3 d = mat3(bodyToLens[i]) * body;
    float r = length(d.xy);
    float t = min(atan(r, d.z), lensK4Theta[i].y);
    float t2 = t * t;
    vec4 k = lensK[i];
    float td = t * (1.0 + t2 * (k.x + t2 * (k.y + t2 * (k.z + t2 * (k.w + t2 * lensK4Theta[i].x)))));
    vec2 uv = lensFocalCentre[i].zw + lensFocalCentre[i].xy * (r > 1e-7 ? d.xy / r : vec2(0.0)) * td;
    uv.x = lensK4Theta[i].z + uv.x * lensK4Theta[i].w;
    return i == 1 && mode.y == 1 ? fetch1(uv) : fetch0(uv);
}

// Clipped highlights stay white.
vec3 evened(vec3 c, vec3 gain) {
    float top = max(c.r, max(c.g, c.b));
    return c * mix(gain, max(gain, vec3(1.0)), smoothstep(0.88, 0.99, top));
}

// How far inside the ball the ray passes when `wide` is above 1; it misses it below 0.
float insideBall(vec2 p, float wide) {
    float along = wide * (wide + 1.0) / length(vec3(p.x, wide + 1.0, p.y));
    return along * along - (wide * wide - 1.0);
}

// The whole scene as a panorama, for frame.z below 0.
vec3 sphereRay() {
    vec2 a = ndc * vec2(PI, 0.5 * PI);
    return vec3(sin(a.x) * cos(a.y), cos(a.x) * cos(a.y), sin(a.y));
}

vec3 viewRay(vec2 p, float wide) {
    // Rectilinear keeps lines straight; stereographic copes with very wide views. `wide` mixes them.
    vec3 straight = normalize(vec3(p.x, 1.0, p.y));
    if (wide <= 0.0) return straight;
    if (wide > 1.0) {
        // The eye has backed out of the sphere, by wide - 1 radii, and looks through it at the far side.
        vec3 ray = normalize(vec3(p.x, wide + 1.0, p.y));
        return (wide * ray.y + sqrt(max(insideBall(p, wide), 0.0))) * ray - vec3(0.0, wide, 0.0);
    }
    float r = length(p);
    float theta = mix(atan(r), 2.0 * atan(r * 0.5), wide);
    vec2 dir = r > 1e-7 ? p / r : vec2(0.0);
    return vec3(dir.x * sin(theta), cos(theta), dir.y * sin(theta));
}

// Gives back the light that a shadow took.
vec3 lit(vec3 c, vec3 body) {
    if (shadow.w < 0.5) return c;
    vec3 d = mat3(boxFromBody) * normalize(body);
    vec2 at = 2.0 * d.xz / max(1.0 + d.y, 1e-3) * shadowReach.xy;
    if (max(abs(at.x), abs(at.y)) >= 1.0) return c;
    return min(c / (1.0 - shadow.rgb * textureLod(cover, at * 0.5 + 0.5, 0.0).r), vec3(1.0));
}

// What lies in a direction, with the clip's look.
vec3 scene(vec3 body) {
    if (mode.x == 2) {
        vec2 uv = vec2(atan(body.x, body.y) / (2.0 * PI) + 0.5, acos(clamp(body.z, -1.0, 1.0)) / PI);
        return looked(lit(fetch0(uv), body));
    }
    // Each lens is trusted more the closer the direction is to its own axis.
    float t0 = lensTheta(0, body), t1 = lensTheta(1, body);
    float w1 = smoothstep(-frame.w, frame.w, 0.5 * (t0 - t1));
    vec3 ray[2] = vec3[2](body, body);
    vec3 gain[2] = vec3[2](vec3(1.0), vec3(1.0));
    if (mode.z == 1) {
        vec2 a = vec2(atan(body.x, body.z), asin(clamp(body.y / length(body), -1.0, 1.0)));
        float at = fract(a.x / (2.0 * PI)) * 128.0;
        int i = int(at) & 127;
        vec4 fix = mix(join[i], join[(i + 1) & 127], fract(at));
        // Each lens moves half way to meet the other. Both corrections fade out where nobody can compare.
        float away = abs(a.y), turn = fix.w * (1.0 - smoothstep(frame.w, 0.26, away));
        vec3 even = fix.rgb * (1.0 - smoothstep(frame.w, 0.9, away));
        int front = mode.w;
        ray[front] = fromJoin(vec2(a.x, a.y - turn));
        ray[1 - front] = fromJoin(vec2(a.x, a.y + turn));
        gain[front] = exp(-even);
        gain[1 - front] = exp(even);
    }
    vec3 c = vec3(0.0);
    if (w1 < 1.0) c += (1.0 - w1) * evened(sampleLens(0, ray[0]), gain[0]);
    if (w1 > 0.0) c += w1 * evened(sampleLens(1, ray[1]), gain[1]);
    return looked(lit(clamp(c, 0.0, 1.0), body));
}

void main() {
    if (mode.x == 0) {
        vec2 at = ndc;
        if (frame.z < 0.0) {
            vec3 ray = sphereRay();
            if (ray.y < 0.01) { outColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
            at = ray.xz / (ray.y * vec2(frame.x * frame.y, frame.x));
            if (abs(at.x) > 1.0 || abs(at.y) > 1.0) { outColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
        }
        vec2 p = at * flatMap.xy + lensFocalCentre[0].zw;
        if (abs(p.x) > 1.0 || abs(p.y) > 1.0) { outColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
        // Undo the clockwise turn the player applies.
        int q = int(flatMap.z + 0.5);
        if (q == 1) p = vec2(-p.y, p.x); else if (q == 2) p = -p; else if (q == 3) p = vec2(p.y, -p.x);
        outColor = vec4(looked(fetch0(vec2(p.x, -p.y) * 0.5 + 0.5)), 1.0);
        return;
    }
    if (mode.x == 3) {
        // The front lens on the left, the rear one on the right. Averaged across, as the strip is narrow.
        int side = ndc.x < 0.0 ? 0 : 1;
        vec3 sum = vec3(0.0);
        for (int i = 0; i < 8; ++i) {
            float x = fract(ndc.x + 1.0) + ((float(i) + 0.5) / 8.0 - 0.5) / 512.0;
            sum += sampleLens(side == 0 ? mode.w : 1 - mode.w, fromJoin(vec2(2.0 * PI * x, ndc.y * frame.w)));
        }
        outColor = vec4(sum / 8.0, 1.0);
        return;
    }
    if (frame.z < 0.0) {
        outColor = vec4(scene(mat3(viewToBody) * sphereRay()), 1.0);
        return;
    }
    vec2 p = vec2(ndc.x * frame.y, ndc.y);
    // The edge of the ball is softened over a pixel. Worked out here, as it can't be inside the loop.
    float inside = insideBall(p * frame.x, frame.z), pixel = max(fwidth(inside), 1e-6);
    int side = int(end.w + 0.5);
    if (side > 0) {
        vec2 across = vec2(dFdx(p.x), dFdy(p.y));
        vec3 sum = vec3(0.0);
        for (int i = 0; i < side * side; ++i) {
            vec2 off = (vec2(float(i % side), float(i / side)) + 0.5) / float(side) - 0.5;
            sum += scene(mat3(viewToBody) * viewRay((p + off * across) * frame.x, frame.z));
        }
        outColor = vec4(sum / float(side * side), 1.0);
        return;
    }
    int moments = int(end.z + 0.5);
    if (moments < 2) {
        float shownPart = frame.z > 1.0 ? clamp(inside / pixel, 0.0, 1.0) : 1.0;
        outColor = vec4(scene(mat3(viewToBody) * viewRay(p * frame.x, frame.z)) * shownPart, 1.0);
        return;
    }
    // Light adds up while the shutter is open. Squaring comes close enough to turning colours into light.
    vec3 sum = vec3(0.0);
    for (int i = 0; i < moments; ++i) {
        float at = (float(i) + 0.5) / float(moments);
        float tall = mix(frame.x, end.x, at), wide = mix(frame.z, end.y, at);
        vec3 ray = viewRay(p * tall, wide);
        vec3 c = scene(normalize(mix(mat3(viewToBody) * ray, mat3(endToBody) * ray, at)));
        if (wide > 1.0) c *= clamp(insideBall(p * tall, wide) / pixel, 0.0, 1.0);
        sum += c * c;
    }
    outColor = vec4(sqrt(sum / float(moments)), 1.0);
}
