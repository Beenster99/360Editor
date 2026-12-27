#include "thumbnail/FrameScore.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace e360 {

FrameLooks looksOf(const QImage& picture) {
    const QImage p = picture.convertToFormat(QImage::Format_RGB888);
    const int w = p.width(), h = p.height();
    if (w < 3 || h < 3) return {};
    std::vector<double> grey(size_t(w) * size_t(h));
    double rg = 0, rg2 = 0, yb = 0, yb2 = 0, sum = 0, sum2 = 0, lost = 0;
    for (int y = 0; y < h; ++y) {
        const uchar* row = p.constScanLine(y);
        for (int x = 0; x < w; ++x) {
            const double r = row[x * 3], g = row[x * 3 + 1], b = row[x * 3 + 2], l = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            grey[size_t(y) * size_t(w) + size_t(x)] = l;
            const double a = r - g, c = (r + g) / 2 - b;
            rg += a, rg2 += a * a, yb += c, yb2 += c * c, sum += l, sum2 += l * l;
            lost += l < 12 || l > 250;
        }
    }
    const double n = double(w) * h;
    const auto spread = [&](double s, double s2) { return std::max(0.0, s2 / n - s / n * s / n); };
    // Fine detail: how far each pixel is from the mean of its neighbours. The square root keeps a few hard edges from
    // counting for more than detail everywhere.
    double detail = 0;
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            detail += std::sqrt(std::abs(4 * grey[i] - grey[i - 1] - grey[i + 1] - grey[i - size_t(w)] - grey[i + size_t(w)]));
        }
    // Colourfulness after Hasler and Suesstrunk, 2003.
    return {detail / (double(w - 2) * (h - 2)), std::sqrt(spread(rg, rg2) + spread(yb, yb2)) + 0.3 * std::hypot(rg / n, yb / n), std::sqrt(spread(sum, sum2)), lost / n};
}

std::vector<size_t> bestFrames(const std::vector<FrameLooks>& looks, const std::vector<double>& seconds, size_t count, double apart) {
    const size_t n = std::min(looks.size(), seconds.size());
    // Where each picture stands among the others, 0 to 1.
    const auto standing = [&](double FrameLooks::*what) {
        std::vector<double> all(n), out(n);
        for (size_t i = 0; i < n; ++i) all[i] = looks[i].*what;
        std::sort(all.begin(), all.end());
        for (size_t i = 0; i < n; ++i) out[i] = n < 2 ? 1 : double(std::lower_bound(all.begin(), all.end(), looks[i].*what) - all.begin()) / double(n - 1);
        return out;
    };
    const auto sharp = standing(&FrameLooks::sharp), colourful = standing(&FrameLooks::colourful), contrast = standing(&FrameLooks::contrast);
    std::vector<double> score(n);
    for (size_t i = 0; i < n; ++i) score[i] = 0.45 * sharp[i] + 0.35 * colourful[i] + 0.2 * contrast[i] - 1.5 * std::max(0.0, looks[i].lost - 0.15);
    std::vector<size_t> order(n), out;
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return score[a] > score[b]; });
    for (size_t i : order) {
        if (out.size() >= count) break;
        if (std::all_of(out.begin(), out.end(), [&](size_t o) { return std::abs(seconds[o] - seconds[i]) >= apart; })) out.push_back(i);
    }
    return out;
}

}  // namespace e360
