// What the steps that take out picture noise share. See CleanPass, which also says what the numbers mean.
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 result;
layout(std140, binding = 1) uniform Info {
    mat4 beforeFromNow;  // camera axes of this picture to those of the one before
    vec4 lens;           // half height and wide of the view now, then before
    vec2 size;           // of the picture, in pixels
    float aspect, yUp;
    float usual;         // the noise: how far a pixel is off, usually
    float cell;          // pixels of this picture to one of the clip
    int known;           // 0: nothing is known of the picture before, 1: the view hasn't moved, 2: it has
    int unused;
};

// Places run from 0 to 1, from the top left corner.
vec4 at(sampler2D t, vec2 p) { return textureLod(t, vec2(p.x, yUp > 0.5 ? 1.0 - p.y : p.y), 0.0); }
vec2 here() { return vec2(ndc.x, -ndc.y) * 0.5 + 0.5; }

// Where the picture before showed what is at `p` now, if only the view moved. The way there is that of view.frag, the way
// back undoes it.
vec2 placeBefore(vec2 p) {
    if (known != 2) return p;
    vec2 q = vec2((p.x * 2.0 - 1.0) * aspect, 1.0 - p.y * 2.0) * lens.x;
    float r = length(q), theta = mix(atan(r), 2.0 * atan(r * 0.5), lens.y);
    vec2 way = r > 1e-7 ? q / r : vec2(0.0);
    vec3 d = mat3(beforeFromNow) * vec3(way.x * sin(theta), cos(theta), way.y * sin(theta));
    theta = acos(clamp(d.y, -1.0, 1.0));
    float across = length(d.xz);
    if (lens.w <= 0.0 && theta > 1.5) return vec2(-9.0);
    r = theta < 1.4 ? tan(theta) : 2.0 * tan(min(theta, 3.0) * 0.5);
    for (int i = 0; i < 6 && lens.w > 0.0; ++i) {
        float off = mix(atan(r), 2.0 * atan(r * 0.5), lens.w) - theta;
        r = max(0.0, r - off / mix(1.0 / (1.0 + r * r), 1.0 / (1.0 + r * r * 0.25), lens.w));
    }
    q = (across > 1e-7 ? d.xz / across : vec2(0.0)) * r / lens.z;
    return vec2(q.x / aspect, -q.y) * 0.5 + 0.5;
}
float light(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
// A difference as brightness and two colours, so that noise is about as strong in all three.
vec3 parts(vec3 d) { return vec3(light(d), 0.55 * (d.r - light(d)), 0.55 * (d.b - light(d))); }
bool inside(vec2 p) { return all(greaterThanEqual(p, vec2(0.0))) && all(lessThanEqual(p, vec2(1.0))); }
