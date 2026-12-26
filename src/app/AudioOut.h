// Plays the sound that goes with the pictures.
#pragma once

#include <QAudioSink>
#include <QIODevice>
#include <QMutex>
#include <memory>
#include <vector>

namespace e360 {

// A queue the sound card reads from. Gives silence when it runs dry, so the device never stops.
class SoundQueue : public QIODevice {
public:
    explicit SoundQueue(QObject* parent = nullptr) : QIODevice(parent) {}
    void append(std::vector<int16_t> samples);
    void drop();
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override;

protected:
    qint64 readData(char* data, qint64 max) override;
    qint64 writeData(const char*, qint64) override { return -1; }

private:
    mutable QMutex m_mutex;
    std::vector<int16_t> m_samples;
    size_t m_read = 0;
};

class AudioOut : public QObject {
public:
    explicit AudioOut(QObject* parent = nullptr);
    void append(std::vector<int16_t> samples) { m_queue.append(std::move(samples)); }

    void start();
    void stop();
    void clear() { m_queue.drop(); }
    void setVolume(double v);

private:
    SoundQueue m_queue;
    std::unique_ptr<QAudioSink> m_sink;
    double m_volume = 1.0;
};

}  // namespace e360
