// Plays the sound that goes with the pictures.
#pragma once

#include <QAudioSink>
#include <QIODevice>
#include <QMutex>
#include <memory>
#include <vector>

namespace e360 {

// A queue the sound card reads from. Every sample has its place in the clip, counted in samples from the
// clip's start, so a gap plays as silence and never shifts what follows.
class SoundQueue : public QIODevice {
public:
    explicit SoundQueue(QObject* parent = nullptr) : QIODevice(parent) {}
    // Adds stereo samples that belong at `at`.
    void append(int64_t at, std::vector<int16_t> samples);
    void drop();
    // The next read continues from here. Sound already added is kept.
    void moveTo(int64_t at);
    int64_t position() const;
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override;

protected:
    qint64 readData(char* data, qint64 max) override;
    qint64 writeData(const char*, qint64) override { return -1; }

private:
    mutable QMutex m_mutex;
    std::vector<int16_t> m_samples;
    int64_t m_first = 0;  // place of m_samples[0]
    int64_t m_next = 0;   // place the next read starts from
};

class AudioOut : public QObject {
public:
    explicit AudioOut(QObject* parent = nullptr);
    // Adds sound that starts `time` seconds into the clip.
    void append(double time, std::vector<int16_t> samples);

    // Plays from `time` in the clip. False if there is nothing to play on.
    bool start(double time);
    // Goes quiet but keeps the sound that is waiting.
    void stop();
    // The moment of the clip that is coming out of the speakers.
    double heard() const;
    // Skips so that `time` is what comes out next.
    void skipTo(double time);
    void clear() { m_queue.drop(); }
    void setVolume(double v);

private:
    int64_t waiting() const;  // samples in the sound card's own buffer
    SoundQueue m_queue;
    std::unique_ptr<QAudioSink> m_sink;
    double m_volume = 1.0;
};

}  // namespace e360
