// The preview: a Qt Quick item that draws the player's current pictures with the GPU.
#pragma once

#include "color/Cube.h"
#include "media/ClipReader.h"
#include "render/Blend.h"
#include "render/Effects.h"
#include "render/Overlay.h"
#include "render/ViewUniforms.h"

#include <QQuickRhiItem>
#include <atomic>
#include <memory>

namespace e360 {

// What is on screen now. Shared so the render thread can hold it while the next one arrives.
struct Shown {
    std::shared_ptr<const ClipInfo> clip;
    FrameSet frames;
};

// How many pictures reached the screen, by the way they took. Counted on the render thread.
struct PictureRoutes {
    std::atomic<int> direct{0};  // never left the graphics card
    std::atomic<int> memory{0};  // copied through system memory
};

// The picture of a neighbouring section, while one takes over from the other.
struct Beside {
    std::shared_ptr<const Shown> shown;
    CameraPose pose;
    Rotation bodyFromView = kNoRotation;
    JoinSettings join;
    std::shared_ptr<const Cube> look;
    EffectSettings effects;
    Framing framing;
    ShadowSettings shadow = {};
    std::optional<Sweep> sweep = {};
};

class SphereView : public QQuickRhiItem {
    Q_OBJECT
    Q_PROPERTY(double yaw READ yaw WRITE setYaw NOTIFY poseChanged)
    Q_PROPERTY(double pitch READ pitch WRITE setPitch NOTIFY poseChanged)
    Q_PROPERTY(double roll READ roll WRITE setRoll NOTIFY poseChanged)
    Q_PROPERTY(double fov READ fov WRITE setFov NOTIFY poseChanged)
    Q_PROPERTY(double wide READ wide WRITE setWide NOTIFY poseChanged)
    Q_PROPERTY(double maxFov READ maxFov NOTIFY poseChanged)

public:
    static constexpr double kMinFov = kNarrowestFov;

    explicit SphereView(QQuickItem* parent = nullptr);
    double yaw() const { return m_pose.yaw; }
    double pitch() const { return m_pose.pitch; }
    double roll() const { return m_pose.roll; }
    double fov() const { return m_pose.fov; }
    double wide() const { return m_pose.wide; }
    double maxFov() const { return e360::maxFov(m_pose.wide); }
    void setYaw(double v);
    void setPitch(double v);
    void setRoll(double v);
    void setFov(double v);
    void setWide(double v);

    // Moves the view as if the picture were dragged by this many pixels.
    Q_INVOKABLE void drag(double dx, double dy);
    Q_INVOKABLE void resetView();

    void show(std::shared_ptr<const Shown> shown);
    // The stabiliser's answer for the picture being shown.
    void setBodyFromView(const Rotation& r);
    const Rotation& bodyFromView() const { return m_bodyFromView; }
    void setJoin(const JoinSettings& s);
    const JoinSettings& join() const { return m_join; }
    void setLook(std::shared_ptr<const Cube> cube);  // null for the clip's own colours
    const std::shared_ptr<const Cube>& look() const { return m_look; }
    void setEffects(const EffectSettings& s);
    const EffectSettings& effects() const { return m_effects; }
    void setShadow(const ShadowSettings& s);  // for the picture being shown
    const ShadowSettings& shadow() const { return m_shadow; }
    // On top of the pose, for the picture shape that shows.
    void setFraming(const Framing& f);
    const Framing& framing() const { return m_framing; }
    CameraPose framedPose() const { return framed(m_pose, m_framing); }  // what 360 footage is really drawn with
    // Motion blur for the view as it is now. Moving the view takes it away.
    void setSweep(const std::optional<Sweep>& s);
    const std::optional<Sweep>& sweep() const { return m_sweep; }
    const std::shared_ptr<const Shown>& shown() const { return m_shown; }
    // How the picture is mixed with that of a neighbouring section. `beside` is only used where the mix asks for it.
    void setMix(const Mix& mix, const Beside& beside);
    const Mix& mix() const { return m_mix; }
    const Beside& beside() const { return m_beside; }
    // Pictures that lie over the video, the last on top.
    void setOverlays(std::vector<Overlay> overlays);
    const std::vector<Overlay>& overlays() const { return m_overlays; }
    // The size of the picture in pixels of the screen.
    QSize pixels() const;
    // The body direction under a point of the item, in pixels.
    std::optional<std::array<double, 3>> directionAt(double x, double y) const;
    const CameraPose& pose() const { return m_pose; }
    const std::shared_ptr<PictureRoutes>& routes() const { return m_routes; }
    void setPose(CameraPose pose);  // everything at once, put within limits

signals:
    void poseChanged();

protected:
    QQuickRhiItemRenderer* createRenderer() override;

private:
    void changed();
    CameraPose m_pose;
    Rotation m_bodyFromView = kNoRotation;
    JoinSettings m_join;
    std::shared_ptr<const Cube> m_look;
    EffectSettings m_effects;
    ShadowSettings m_shadow;
    Framing m_framing;
    std::optional<Sweep> m_sweep;
    std::shared_ptr<const Shown> m_shown;
    Mix m_mix;
    Beside m_beside;
    std::vector<Overlay> m_overlays;
    std::shared_ptr<PictureRoutes> m_routes = std::make_shared<PictureRoutes>();
};

}  // namespace e360
