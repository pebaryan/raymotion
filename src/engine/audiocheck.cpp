// audiocheck.cpp -- sound and caption faults (see rmtn/audiocheck.hpp).
#include "rmtn/audiocheck.hpp"
#include "rmtn/loudness.hpp"
#include "rmtn/media.hpp"
#include "rmtn/subtitles.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rmtn {
namespace media {
namespace {

// Whether anything in [from, to) seconds of `pcm` is above -40 dBFS (20 ms windows).
bool sounds(const std::vector<float>& pcm, int rate, double from, double to) {
    const long long n = (long long)(pcm.size() / 2), win = std::max(1, rate / 50);
    long long a = std::max(0LL, (long long)(from * rate));
    const long long b = std::min(n, (long long)(to * rate));
    for (; a < b; a += win) {
        const long long e = std::min(b, a + win);
        double sum = 0;
        for (long long i = a * 2; i < e * 2; i++) sum += (double)pcm[(size_t)i] * pcm[(size_t)i];
        if (std::sqrt(sum / ((e - a) * 2)) > 0.01) return true;
    }
    return false;
}

std::string num(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.1f", v);
    return b;
}

std::string fileName(const std::string& path) {
    const size_t k = path.find_last_of("/\\");
    return k == std::string::npos ? path : path.substr(k + 1);
}

size_t characters(const std::string& s) {
    size_t n = 0;
    for (unsigned char ch : s) n += (ch & 0xC0) != 0x80 && ch != '\n';
    return n;
}

} // namespace

AudioReport checkAudio(const Comp& c, const CheckOptions& o, int rate) {
    AudioReport r;
    const double seconds = (double)c.duration / c.fps;
    auto issue = [&](double t, const std::string& what) { r.issues.push_back({ t, what }); };

    // Voice lines.
    std::vector<PlacedClip> voice;
    for (const PlacedClip& p : placedClips(c, rate))
        if (p.clip->bus == AudioBus::Voice) voice.push_back(p);
    std::stable_sort(voice.begin(), voice.end(), [](const PlacedClip& a, const PlacedClip& b) { return a.start < b.start; });
    for (size_t i = 0; i < voice.size(); i++) {
        const PlacedClip& p = voice[i];
        if (i + 1 < voice.size() && voice[i + 1].start < p.end - 0.05)
            issue(voice[i + 1].start, "voice lines overlap: " + fileName(p.clip->file) + " and " + fileName(voice[i + 1].clip->file));
        if (p.fileEnd - p.stoppedAt > 0.05 && sounds(decodeAudio(p.clip->file, rate), rate, p.stoppedAt, p.fileEnd))
            issue(p.end, "voice line cut off: " + fileName(p.clip->file) + " loses its last " + num(p.fileEnd - p.stoppedAt) + " s");
    }

    // The mix itself.
    const bool audible = hasAudio(c);
    const std::vector<float> mix = audible ? mixAudio(c, rate) : std::vector<float>();
    r.loudness = integratedLoudness(mix, rate);
    r.truePeak = truePeakDb(mix, rate);
    if (audible) {
        const size_t n = mix.size() / 2, win = (size_t)std::max(1, rate / 10);
        const double threshold = std::pow(10.0, o.silenceDb / 20);
        double from = -1;
        for (size_t at = 0;; at += win) {
            bool quiet = false;
            if (at < n) {
                const size_t end = std::min(n, at + win);
                double sum = 0;
                for (size_t i = at * 2; i < end * 2; i++) sum += (double)mix[i] * mix[i];
                quiet = std::sqrt(sum / ((end - at) * 2)) <= threshold;
            }
            if (quiet) { if (from < 0) from = (double)at / rate; }
            else {
                const double to = std::min((double)at / rate, seconds);
                if (from >= 0 && to - from > o.maxSilence) issue(from, "silent for " + num(to - from) + " s");
                from = -1;
            }
            if (at >= n) break;
        }
        if (!std::isnan(c.mix.loudness) && std::fabs(r.loudness - c.mix.loudness) > 1)
            issue(0, "loudness " + num(r.loudness) + " LUFS misses the target " + num(c.mix.loudness));
        if (r.truePeak > -1) issue(0, "true peak " + num(r.truePeak) + " dBTP: lossy encoding may clip");
    }

    // Captions.
    if (c.subtitles) {
        const std::vector<sub::Cue>& cues = c.subtitles->cues;
        for (size_t i = 0; i < cues.size(); i++) {
            const sub::Cue& q = cues[i];
            const double length = q.end - q.start;
            const std::string name = "caption \"" + q.text.substr(0, q.text.find('\n')) + "\"";
            if (length < o.minCueSeconds) issue(q.start, name + " shows for only " + num(length) + " s");
            else if (characters(q.text) / length > o.maxCharsPerSecond)
                issue(q.start, name + " needs " + num(characters(q.text) / length) + " characters per second");
            if (i + 1 < cues.size() && cues[i + 1].start < q.end - 1e-3) issue(cues[i + 1].start, name + " overlaps the next one");
            if (q.end > seconds + 1e-3) issue(q.start, name + " ends after the composition");
            if (voice.empty() || q.start >= seconds) continue;
            bool heard = false;
            for (const PlacedClip& p : voice) {
                const double a = std::max(q.start, p.start), b = std::min(q.end, p.end);
                if (b <= a) continue;
                // the same stretch in the file's seconds
                const double at = p.clip->startFrom + (a - p.start) * p.clip->playbackRate;
                heard = heard || sounds(decodeAudio(p.clip->file, rate), rate, at, at + (b - a) * p.clip->playbackRate);
            }
            if (!heard) issue(q.start, name + " is shown while no voice is heard");
        }
    }
    std::stable_sort(r.issues.begin(), r.issues.end(), [](const AudioIssue& a, const AudioIssue& b) { return a.time < b.time; });
    return r;
}

} // namespace media
} // namespace rmtn
