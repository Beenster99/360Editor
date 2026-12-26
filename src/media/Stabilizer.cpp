#include "media/Stabilizer.h"

#include "osv/container/OsvFile.h"
#include "osv/geom/AttitudeTrack.h"
#include "osv/geom/Stabilization.h"
#include "osv/meta/MetadataTrack.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace e360 {
namespace {

using osv::Mat3d;
using osv::Quatd;
using osv::Vec3d;

Quatd quat(const Stabilizer::Attitude& a) { return {a.w, a.x, a.y, a.z}; }
Stabilizer::Attitude attitude(const Quatd& q) { return {q.w, q.x, q.y, q.z}; }

// Average of the attitudes in [first, last), weighted by a Gaussian around `centre` seconds.
template <class TimeOf, class QuatOf>
Quatd gaussianMean(size_t first, size_t last, double centre, double sigma, const Quatd& about, TimeOf time, QuatOf q) {
    const Quatd inverse = about.conj();
    Vec3d sum;
    double weights = 0;
    for (size_t i = first; i < last; ++i) {
        const double d = (time(i) - centre) / sigma;
        const double w = std::exp(-0.5 * d * d);
        sum += osv::geom::quatLog(inverse * q(i)) * w;  // quatLog takes the short way round
        weights += w;
    }
    return weights > 0 ? (about * osv::geom::quatExp(sum / weights)).normalized() : about;
}

// The turn about the vertical in `q`, leaving out all tilt. Unlike yaw from yaw/pitch/roll angles it
// stays calm when the camera points straight up or down; only a fully upside-down pose has no answer.
Quatd headingOf(const Quatd& q) {
    const double n = std::hypot(q.w, q.z);
    return n > 1e-9 ? Quatd{q.w / n, 0, 0, q.z / n} : Quatd::identity();
}

// How the camera was usually held, from the average direction of "up" in body axes. Levelling measures
// tilt from here, so a camera mounted sideways or upside down for the whole clip works too.
Quatd uprightPose(const std::vector<Stabilizer::Attitude>& attitudes, CameraModel camera) {
    Vec3d sum;
    for (const auto& a : attitudes) sum += quat(a).toMatrix().transposed() * Vec3d{0, 0, 1};
    const double n = sum.norm() / double(attitudes.size());
    const Vec3d up = n > 0.2 ? sum.normalized() : Vec3d{0, 0, 1};
    // Face where the front lens looks, or if that is straight up or down, where it would look once tilted
    // back to level. The Avata's nose is always body -Z.
    Vec3d ahead{0, 1, 0};
    if (std::abs(up.y) > 0.9) ahead = {0, 0, camera == CameraModel::Avata360 || up.y > 0 ? -1.0 : 1.0};
    const Vec3d forward = (ahead - up * ahead.dot(up)).normalized();
    return Quatd::fromMatrix(Mat3d::fromColumns(forward.cross(up), forward, up));
}

}  // namespace

std::shared_ptr<const Stabilizer> Stabilizer::fromAttitudes(std::vector<double> times,
                                                            std::vector<Attitude> attitudes, CameraModel camera) {
    if (times.empty() || times.size() != attitudes.size()) return nullptr;
    std::shared_ptr<Stabilizer> s(new Stabilizer);
    s->m_times = std::move(times);
    s->m_attitudes = std::move(attitudes);
    s->m_bodyFromUpright = attitude(uprightPose(s->m_attitudes, camera));

    const Vec3d up = quat(s->m_bodyFromUpright).toMatrix() * Vec3d{0, 0, 1};
    char text[160];
    std::snprintf(text, sizeof text, "Motion: %zu frames. Up is usually right %.2f, front %.2f, top %.2f",
                  s->m_times.size(), up.x, up.y, up.z);
    s->m_notes.push_back(text);
    return s;
}

std::shared_ptr<const Stabilizer> Stabilizer::load(const std::filesystem::path& clip, CameraModel camera,
                                                   std::string& error) {
    using namespace osv;
    auto file = OsvFile::open(clip);
    if (!file.ok()) {
        error = file.error().toString();
        return nullptr;
    }
    auto meta = meta::MetadataTrack::load(file.value());
    if (!meta.ok()) {
        error = meta.error().toString();
        return nullptr;
    }
    const meta::MetadataTrack& track = meta.value();
    const TrackInfo* info = file.value().track(track.trackId());

    geom::AttitudeTrack::Options options;
    options.dense = track.clip().imuSamplingRate > 0;
    auto built = geom::AttitudeTrack::build(track, options);
    if (!built.ok()) {
        error = built.error().toString();
        return nullptr;
    }
    const auto& samples = built.value().samples();

    // OpenOSV goes by the field layout, takes an Osmo 360 II for an Avata 360 and applies the way that
    // drone carries its camera. The Osmo is held in the hand: take the mounting off again.
    Quatd undo = Quatd::identity();
    if (camera == CameraModel::Osmo360II) undo = Quatd::fromMatrix(geom::productMount(track.schema()));

    // Only the attitude at each picture is needed, so vibration is filtered there and nowhere else.
    const double cutoff = geom::captureMatchedCutoffHz(track.clip(), geom::kStabilisationVibrationCutoffHz);
    const double sigmaUs = 0.1325e6 / cutoff;  // -3 dB at the cutoff
    std::vector<double> times;
    std::vector<Attitude> attitudes;
    size_t first = 0, last = 0;
    for (uint32_t i = 0; i < track.frameCount(); ++i) {
        const auto frame = track.frame(i);
        if (!frame.ok()) continue;
        const double us = double(frame.value().timestampUs);
        // The camera's clock need not run with the video's (slow motion), so take the time from the track.
        const double seconds = info && info->timescale ? double(info->samples.sampleDts(i)) / info->timescale
                                                       : (us - built.value().beginUs()) / 1e6;
        if (!times.empty() && seconds <= times.back()) continue;
        Quatd q = built.value().worldFromBody(us);
        if (built.value().dense()) {
            while (first < samples.size() && samples[first].tUs < us - 3 * sigmaUs) ++first;
            last = std::max(last, first);
            while (last < samples.size() && samples[last].tUs <= us + 3 * sigmaUs) ++last;
            q = gaussianMean(first, last, us, sigmaUs, q, [&](size_t k) { return samples[k].tUs; },
                             [&](size_t k) { return samples[k].worldFromBody; });
        }
        times.push_back(seconds);
        attitudes.push_back(attitude((q * undo).normalized()));
    }
    auto s = fromAttitudes(std::move(times), std::move(attitudes), camera);
    if (!s) {
        error = "The clip's motion data holds no usable frames.";
        return nullptr;
    }
    char text[160];
    std::snprintf(text, sizeof text, "Motion readings: %zu, %u per second, smoothed above %.0f Hz", samples.size(),
                  track.clip().imuSamplingRate, built.value().dense() ? cutoff : 0.0);
    auto out = std::make_shared<Stabilizer>(*s);
    out->m_notes.push_back(text);
    return out;
}

Stabilizer::Attitude Stabilizer::at(double seconds) const {
    const auto next = std::lower_bound(m_times.begin(), m_times.end(), seconds);
    if (next == m_times.begin()) return m_attitudes.front();
    if (next == m_times.end()) return m_attitudes.back();
    const size_t i = size_t(next - m_times.begin());
    const double f = (seconds - m_times[i - 1]) / (m_times[i] - m_times[i - 1]);
    return attitude(Quatd::slerp(quat(m_attitudes[i - 1]), quat(m_attitudes[i]), f));
}

Stabilizer::Attitude Stabilizer::smoothed(double seconds, double sigma) const {
    seconds = std::clamp(seconds, m_times.front(), m_times.back());
    const double reach = 3 * sigma;
    const auto first = std::lower_bound(m_times.begin(), m_times.end(), seconds - reach);
    const auto last = std::upper_bound(first, m_times.end(), seconds + reach);
    return attitude(gaussianMean(size_t(first - m_times.begin()), size_t(last - m_times.begin()), seconds,
                                 sigma, quat(at(seconds)), [&](size_t k) { return m_times[k]; },
                                 [&](size_t k) { return quat(m_attitudes[k]); }));
}

Rotation Stabilizer::bodyFromView(double seconds, const StabilizeSettings& settings) const {
    if (!settings.steady && !settings.level && !settings.lockDirection) return kNoRotation;
    const Quatd now = quat(at(seconds));
    // The pose the view would have if it followed the camera as asked, before levelling.
    Quatd follow = now;
    if (settings.lockDirection) follow = quat(m_attitudes.front());
    else if (settings.steady) {
        const double amount = std::clamp(settings.smoothness, 0.0, 1.0);
        follow = quat(smoothed(seconds, 0.05 + 2 * amount * amount));
    }
    if (settings.level) follow = headingOf(follow * quat(m_bodyFromUpright));
    const Mat3d m = (now.conj() * follow).normalized().toMatrix();
    Rotation out;
    std::copy(std::begin(m.m), std::end(m.m), out.begin());
    return out;
}

}  // namespace e360
