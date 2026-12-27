#include "words/Words.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>

namespace e360 {
namespace {

constexpr double kBreak = 0.8;                      // a pause this long always starts a new caption
constexpr double kLinger = 0.35, kShortest = 1.0;   // seconds a caption stays after its last word, and in all
constexpr double kBreath = 0.5;

int lettersIn(std::string_view text) {
    return int(std::count_if(text.begin(), text.end(), [](char c) { return (c & 0xC0) != 0x80; }));
}
bool endsSentence(const std::string& w) { return w.find_last_of(".?!") == w.size() - 1; }
bool endsPhrase(const std::string& w) { return w.find_last_of(",;:") == w.size() - 1; }

// On one line, or on two of about the same length. Too long a word stays whole.
Caption layOut(const std::vector<Word>& words, size_t from, size_t to, const CaptionShape& shape) {
    Caption c{words[from].start, words[to - 1].end, {}, 1};
    int whole = -1;
    for (size_t i = from; i < to; ++i) whole += lettersIn(words[i].text) + 1;
    size_t split = to;
    if (whole > shape.letters && shape.lines > 1) {
        int before = -1, best = std::numeric_limits<int>::max();
        for (size_t i = from; i + 1 < to; ++i) {
            before += lettersIn(words[i].text) + 1;
            const int longest = std::max(before, whole - before - 1);
            if (longest < best) best = longest, split = i + 1;
        }
    }
    for (size_t i = from; i < to; ++i) {
        if (i > from) c.text += i == split ? '\n' : ' ';
        c.text += words[i].text;
    }
    if (split < to) c.lines = 2;
    return c;
}

// How badly these words suit as one caption, or infinity when they don't fit.
double cost(const std::vector<Word>& words, size_t from, size_t to, const CaptionShape& shape) {
    if (to - from == 1) return endsSentence(words[from].text) ? 0.6 : 1.2;
    const Caption c = layOut(words, from, to, shape);
    const size_t cut = c.text.find('\n');
    const int first = lettersIn(std::string_view(c.text).substr(0, cut)), second = cut == std::string::npos ? 0 : lettersIn(std::string_view(c.text).substr(cut + 1));
    if (int(to - from) > shape.words || std::max(first, second) > shape.letters) return std::numeric_limits<double>::infinity();
    const double empty = 1 - std::min(1.0, double(first + second) / std::min(shape.letters * shape.lines, shape.words * 7));
    const std::string& last = words[to - 1].text;
    double sum = 0.3 + 0.5 * empty * empty + (endsSentence(last) ? 0 : endsPhrase(last) ? 0.2 : 0.5);
    for (size_t i = from; i + 1 < to; ++i) sum += endsSentence(words[i].text) ? 0.35 : 0;
    return sum;
}

}  // namespace

std::string pack(const std::vector<Word>& words) {
    std::string out;
    char times[64];
    for (const Word& w : words) {
        // In hundredths, which is finer than the times are.
        std::snprintf(times, sizeof times, "%lld %lld ", std::llround(w.start * 100), std::llround(w.end * 100));
        out += times + w.text + '\n';
    }
    return out;
}

std::vector<Word> unpack(std::string_view text) {
    std::vector<Word> out;
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        const std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(text.size(), end + 1));
        long long start = 0, stop = 0;
        const auto a = std::from_chars(line.data(), line.data() + line.size(), start);
        if (a.ec != std::errc() || a.ptr == line.data() + line.size()) continue;
        const auto b = std::from_chars(a.ptr + 1, line.data() + line.size(), stop);
        if (b.ec != std::errc() || b.ptr + 1 >= line.data() + line.size()) continue;
        Word w{double(start) / 100, double(stop) / 100, std::string(b.ptr + 1, line.data() + line.size())};
        if (w.start >= 0 && w.end >= w.start && (out.empty() || w.start >= out.back().start)) out.push_back(std::move(w));
    }
    return out;
}

void correct(std::vector<Word>& words, size_t first, size_t last, std::string_view text) {
    if (first > last || last >= words.size()) return;
    std::vector<Word> fresh;
    double letters = 0;
    for (size_t i = 0; i < text.size();) {
        const size_t from = text.find_first_not_of(" \t\r\n", i);
        if (from == std::string_view::npos) break;
        i = std::min(text.find_first_of(" \t\r\n", from), text.size());
        fresh.push_back({0, 0, std::string(text.substr(from, i - from))});
        letters += lettersIn(fresh.back().text) + 1;
    }
    const double start = words[first].start, whole = words[last].end - start;
    if (fresh.size() == last - first + 1) {
        for (size_t i = 0; i < fresh.size(); ++i) fresh[i].start = words[first + i].start, fresh[i].end = words[first + i].end;
    } else {
        double t = start;
        for (Word& w : fresh) {
            w.start = t;
            t += whole * (lettersIn(w.text) + 1) / letters;
            w.end = t;
        }
    }
    const auto at = words.erase(words.begin() + ptrdiff_t(first), words.begin() + ptrdiff_t(last) + 1);
    words.insert(at, fresh.begin(), fresh.end());
}

double cutBefore(const std::vector<Word>& words, size_t i) {
    const double gap = i > 0 ? words[i].start - words[i - 1].end : words[i].start;
    return words[i].start - std::clamp(gap / 2, 0.0, 0.1);
}

double cutAfter(const std::vector<Word>& words, size_t i) {
    const double breath = words[i].end + kBreath;
    return i + 1 < words.size() ? std::min(breath, cutBefore(words, i + 1)) : breath;
}

std::vector<Caption> captionsOf(const std::vector<Word>& words, const CaptionShape& shape, double end) {
    std::vector<Caption> out;
    for (size_t from = 0; from < words.size();) {
        size_t to = from + 1;
        while (to < words.size() && words[to].start - words[to - 1].end < kBreak) ++to;
        // The cheapest way to divide everything up to each word.
        const size_t n = to - from;
        std::vector<double> best(n + 1, std::numeric_limits<double>::infinity());
        std::vector<size_t> before(n + 1);
        best[0] = 0;
        for (size_t i = 1; i <= n; ++i)
            for (size_t j = i; j-- > 0;) {
                const double c = cost(words, from + j, from + i, shape);
                if (!std::isfinite(c)) break;
                if (best[j] + c < best[i]) best[i] = best[j] + c, before[i] = j;
            }
        const size_t at = out.size();
        for (size_t i = n; i > 0; i = before[i]) out.push_back(layOut(words, from + before[i], from + i, shape));
        std::reverse(out.begin() + ptrdiff_t(at), out.end());
        from = to;
    }
    for (size_t i = 0; i < out.size(); ++i) {
        const double limit = i + 1 < out.size() ? out[i + 1].start : std::max(end, out[i].start);
        const double wanted = std::max(out[i].end + kLinger, out[i].start + kShortest);
        out[i].end = wanted > limit - 0.25 ? limit : wanted;  // no flicker between two that follow closely
    }
    std::erase_if(out, [](const Caption& c) { return c.end - c.start < 0.02; });
    return out;
}

std::string subtitleFile(const std::vector<Caption>& captions) {
    std::string out;
    const auto time = [](double t) {
        const long long ms = std::llround(t * 1000);
        char s[32];
        std::snprintf(s, sizeof s, "%02lld:%02lld:%02lld,%03lld", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
        return std::string(s);
    };
    for (size_t i = 0; i < captions.size(); ++i)
        out += std::to_string(i + 1) + '\n' + time(captions[i].start) + " --> " + time(captions[i].end) + '\n' + captions[i].text + "\n\n";
    return out;
}

}  // namespace e360
