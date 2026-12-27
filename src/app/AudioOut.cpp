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

void SoundQueue::append(int64_t at, std::vector<int16_t> s) {
    QMutexLocker lock(&m_mutex);
    // Forget what was played, but keep the last second in case playback steps back a little.
    if (const int64_t old = std::min(m_next - kRate - m_first, int64_t(m_samples.size() / 2)); old > 10 * kRate) {
        m_samples.erase(m_samples.begin(), m_samples.begin() + ptrdiff_t(old * 2));
        m_first += old;
    }
    if (m_samples.empty()) m_first = at;
    const int64_t gap = at - (m_first + int64_t(m_samples.size() / 2));
    if (gap > kJitter) {
        m_samples.insert(m_samples.end(), size_t(gap * 2), 0);
    } else if (gap < -kJitter) {
        s.erase(s.begin(), s.begin() + ptrdiff_t(std::min(-gap * 2, int64_t(s.size()))));
    }
    m_samples.insert(m_samples.end(), s.begin(), s.end());
}

void SoundQueue::drop() {
    QMutexLocker lock(&m_mutex);
    m_samples.clear();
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

void AudioOut::append(double time, std::vector<int16_t> samples) {
    m_queue.append(std::llround(time * kRate), std::move(samples));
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
