#include "app/AudioOut.h"

#include "media/ClipReader.h"

#include <QAudioDevice>
#include <QMediaDevices>
#include <QMutexLocker>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace e360 {

namespace {
constexpr int64_t kRate = ClipReader::kAudioRate;
constexpr int64_t kJitter = kRate / 50;  // timestamps are rounded; closer than this counts as unbroken
}

void SoundQueue::append(int64_t at, std::vector<int16_t> s, int line) {
    QMutexLocker lock(&m_mutex);
    // Forget what was played, but keep the last second in case playback steps back a little.
    if (const int64_t old = std::min(m_next - kRate - m_first, int64_t(m_samples.size() / 2)); old > 10 * kRate) {
        m_samples.erase(m_samples.begin(), m_samples.begin() + ptrdiff_t(old * 2));
        m_first += old;
    }
    if (const auto known = m_lines.find(line); known != m_lines.end()) {
        const int64_t gap = at - known->second;
        if (gap <= kJitter) at = known->second;
        if (gap < -kJitter) s.erase(s.begin(), s.begin() + ptrdiff_t(std::min(-gap * 2, int64_t(s.size()))));
    }
    if (s.empty()) return;
    const int64_t end = at + int64_t(s.size() / 2);
    m_lines[line] = end;
    if (m_samples.empty()) m_first = at;
    if (at < m_first) {
        m_samples.insert(m_samples.begin(), size_t((m_first - at) * 2), 0);
        m_first = at;
    }
    if (const auto need = size_t((end - m_first) * 2); m_samples.size() < need) m_samples.resize(need);
    int16_t* out = m_samples.data() + (at - m_first) * 2;
    for (size_t i = 0; i < s.size(); ++i) out[i] = int16_t(std::clamp(int(out[i]) + s[i], -32768, 32767));
}

std::vector<int16_t> SoundQueue::peek(int64_t at, int64_t count) const {
    QMutexLocker lock(&m_mutex);
    std::vector<int16_t> out(size_t(count) * 2);
    for (int64_t i = std::max(at, m_first); i < std::min(at + count, m_first + int64_t(m_samples.size() / 2)); ++i)
        for (int64_t c = 0; c < 2; ++c) out[size_t((i - at) * 2 + c)] = m_samples[size_t((i - m_first) * 2 + c)];
    return out;
}

void SoundQueue::drop() {
    QMutexLocker lock(&m_mutex);
    m_samples.clear();
    m_lines.clear();
}

void SoundQueue::moveTo(int64_t at) {
    QMutexLocker lock(&m_mutex);
    m_next = at;
}

int64_t SoundQueue::position() const {
    QMutexLocker lock(&m_mutex);
    return m_next;
}

qint64 SoundQueue::bytesAvailable() const { return 1 << 16; }

qint64 SoundQueue::readData(char* data, qint64 max) {
    QMutexLocker lock(&m_mutex);
    const int64_t want = max / 4;
    auto* out = reinterpret_cast<int16_t*>(data);
    std::memset(out, 0, size_t(want) * 4);
    const int64_t from = std::max(m_next, m_first);
    const int64_t to = std::min(m_next + want, m_first + int64_t(m_samples.size() / 2));
    if (from < to)
        std::memcpy(out + (from - m_next) * 2, m_samples.data() + (from - m_first) * 2, size_t(to - from) * 4);
    m_next += want;
    return want * 4;
}

AudioOut::AudioOut(QObject* parent) : QObject(parent) { m_queue.open(QIODevice::ReadOnly); }

void AudioOut::append(double time, std::vector<int16_t> samples, int line) {
    m_queue.append(std::llround(time * kRate), std::move(samples), line);
}

bool AudioOut::start(double time) {
    m_sink.reset();
    m_queue.moveTo(std::llround(time * kRate));
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull()) return false;
    QAudioFormat f;
    f.setSampleRate(ClipReader::kAudioRate);
    f.setChannelCount(2);
    f.setSampleFormat(QAudioFormat::Int16);
    m_sink = std::make_unique<QAudioSink>(device, f);
    m_sink->setVolume(m_volume);
    m_sink->start(&m_queue);
    return m_sink->error() == QAudio::NoError;
}

int64_t AudioOut::waiting() const {
    return m_sink ? std::max<qint64>(0, m_sink->bufferSize() - m_sink->bytesFree()) / 4 : 0;
}

double AudioOut::heard() const { return double(m_queue.position() - waiting()) / kRate; }

void AudioOut::skipTo(double time) { m_queue.moveTo(std::llround(time * kRate) + waiting()); }

void AudioOut::stop() { m_sink.reset(); }

void AudioOut::setVolume(double v) {
    m_volume = v;
    if (m_sink) m_sink->setVolume(v);
}

}  // namespace e360
