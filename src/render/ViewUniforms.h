// The numbers the shader needs, worked out from a clip and a camera pose. Plain maths, no GPU.
#pragma once

#include "media/ClipReader.h"
#include "media/Stabilizer.h"
#include "render/Framing.h"
#include "render/LensJoin.h"
#include "render/Shadow.h"

namespace e360 {

// Where the virtual camera points. Degrees.
struct CameraPose {
    double yaw = 0;    // right is positive
    double pitch = 0;  // up is positive
    double roll = 0;   // clockwise is positive
    double fov = 90;   // horizontal at 16:9
    double wide = 0;   // 0 rectilinear .. 1 stereographic .. 2 the whole scene inside a ball on black
    bool operator==(const CameraPose&) const = default;
};

// A value of CameraPose::wide for exports only: the whole scene as a 2:1 panorama with the camera's direction in the
// middle. Ordinary footage hangs in it like a screen.
inline constexpr double kWholeSphere = -1;
// The size of that screen: a 16:9 picture this many degrees wide.
inline constexpr double kScreenFov = 100;

// How the view moves while one picture is taken: where it is when the shutter opens and when it closes.
struct Sweep {
    CameraPose open, close;
    bool operator==(const Sweep&) const = default;
};

inline constexpr double kNarrowestFov = 20;
// The widest field of view that makes sense for a value of CameraPose::wide.
double maxFov(double wide);

// Half the height of the picture on the image plane, where 1 is one radian at its centre.
double halfHeight(const CameraPose& pose);

// The nearest pose that can be shown.
CameraPose tidyPose(CameraPose pose);
// Turned as if the picture had been dragged by this much, in parts of its height. Its centre follows exactly.
CameraPose dragPose(CameraPose pose, double dx, double dy);
// The camera with a shape's framing on top. Only for 360 footage; makeUniforms does this itself.
CameraPose framed(const CameraPose& pose, const Framing& framing);

// The direction, in camera axes, seen at a point of the picture: x and y run from -1 to 1, right and up.
// The same sum as viewRay in view.frag. Nullopt on the black round a crystal ball.
std::optional<std::array<double, 3>> viewRay(const CameraPose& pose, double aspect, double x, double y);

// Mirrors the std140 block in view.frag.
struct ViewUniforms {
    float viewToBody[16];
    float bodyToLens[2][16];
    float lensFocalCentre[2][4];
    float lensK[2][4];
    float lensK4Theta[2][4];
    float yuv[3][4];
    float frame[4];
    float flatMap[4];
    int32_t mode[4];
    float join[JoinFix::kSteps][4];
    float endToBody[16];
    float end[4];
    float boxFromBody[16];
    float shadow[4];
    float shadowReach[4];
};
static_assert(sizeof(ViewUniforms) == 64 * 3 + 16 * 6 + 16 * 3 + 16 * 3 + sizeof(JoinFix) + 64 + 16 + 64 + 32);

// `bodyFromView` is Stabilizer::bodyFromView at the picture's time; leave it out for no stabilisation.
// `lookSize` is LookTexture::size.
// `join` is what JoinPass found for these pictures; null leaves the join alone.
ViewUniforms makeUniforms(const ClipInfo& clip, const Picture& picture, const CameraPose& pose, int outWidth,
                          int outHeight, const Rotation& bodyFromView = kNoRotation,
                          const JoinFix* join = nullptr, int lookSize = 0, const Framing& framing = {});

// Blurs the picture along `sweep`. Leaves it alone when that would not show, so a still view stays as sharp as it is.
// `u` must come from makeUniforms with the same `bodyFromView`, size and framing.
void addSweep(ViewUniforms& u, const Sweep& sweep, int outWidth, int outHeight, const Rotation& bodyFromView = kNoRotation,
              const Framing& framing = {});

// How far either side of the join both lenses still see clearly, in radians. 0 when that is too little to compare.
double joinReach(const ClipInfo& clip);
// Draws the strip that JoinFinder reads instead of a view. Only when joinReach is not 0.
ViewUniforms makeJoinUniforms(const ClipInfo& clip, const Picture& picture);

// Draws what ShadowFinder looks at instead of a view, for a square picture of ShadowFinder::kSize pixels.
ViewUniforms makeBoxUniforms(const ClipInfo& clip, const Picture& picture, const ShadowBox& box, const JoinFix* join);
// Takes the shadow out of a view. `found` goes with the box in `settings`; its cover is the texture at binding 7.
void addShadow(ViewUniforms& u, const ShadowSettings& settings, const ShadowFinder::Shadow& found);

// Row-major rotation taking camera axes to body axes.
std::array<double, 9> poseMatrix(const CameraPose& pose);

}  // namespace e360
