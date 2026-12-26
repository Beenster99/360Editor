#include "app/AudioOut.h"

#include "media/ClipReader.h"

#include <QAudioDevice>
#include <QMediaDevices>
#include <QMutexLocker>
#include <algorithm>
#include <cstring>

namespace e360 {

void SoundQueue::append(std::vector<int16_t> s) {
    QMutexLocker lock(&m_mutex);
    if (m_read > 1 << 20) {
        m_samples.erase(m_samples.begin(), m_samples.begin() + ptrdiff_t(m_read));
        m_read = 0;
    }
    m_samples.insert(m_samples.end(), s.begin(), s.end());
}

void SoundQueue::drop() {
    QMutexLocker lock(&m_mutex);
    m_samples.clear();
    m_read = 0;
}

qint64 SoundQueue::bytesAvailable() const { return 1 << 16; }

qint64 SoundQueue::readData(char* data, qint64 max) {
    QMutexLocker lock(&m_mutex);
    max -= max % 4;
    const size_t want = size_t(max) / sizeof(int16_t);
    const size_t have = std::min(want, m_samples.size() - m_read);
    std::memcpy(data, m_samples.data() + m_read, have * sizeof(int16_t));
    std::memset(data + have * sizeof(int16_t), 0, (want - have) * sizeof(int16_t));
    m_read += have;
    return max;
}

AudioOut::AudioOut(QObject* parent) : QObject(parent) { m_queue.open(QIODevice::ReadOnly); }

void AudioOut::start() {
    m_sink.reset();
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull()) return;
    QAudioFormat f;
    f.setSampleRate(ClipReader::kAudioRate);
    f.setChannelCount(2);
    f.setSampleFormat(QAudioFormat::Int16);
    m_sink = std::make_unique<QAudioSink>(device, f);
    m_sink->setVolume(m_volume);
    m_sink->start(&m_queue);
}

void AudioOut::stop() { m_sink.reset(); }

void AudioOut::setVolume(double v) {
    m_volume = v;
    if (m_sink) m_sink->setVolume(v);
}

}  // namespace e360
