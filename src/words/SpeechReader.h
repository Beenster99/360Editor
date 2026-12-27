// Writes down what is said, word by word with its time: Parakeet TDT 0.6B, run on the processor by ONNX Runtime. No Qt.
#pragma once

#include "speech/SpeechFinder.h"
#include "words/Words.h"

#include <memory>

namespace e360 {

class SpeechReader {
public:
    // The names of the files it needs in `folder`.
    static const std::vector<std::string>& files();
    // Takes a second or two, and about 700 MB of memory. Throws when the files are missing or damaged.
    explicit SpeechReader(const std::filesystem::path& folder);
    ~SpeechReader();
    // At most about half a minute of sound, kHearRate samples a second.
    std::vector<Word> read(std::span<const float> samples);

private:
    struct Parts;
    std::unique_ptr<Parts> m;
};

// What is said in the whole clip. Finds speech first, and reads only that, from the microphone that hears it best.
// `progress` gets 0..1. Nothing, with `error` set to a sentence fit to show a person, when it can't; nothing and no
// error when cancelled.
std::optional<std::vector<Word>> readSpeech(const std::filesystem::path& clip, const std::filesystem::path& folder, std::span<const char> finder,
                                            const std::atomic<bool>& cancel, const std::function<void(double)>& progress, std::string& error);

}  // namespace e360
