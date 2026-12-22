// rmtn/audiocheck.hpp -- what is wrong with a composition's sound and captions, found
// without drawing a frame. `raymotion audiocheck <name>` prints it.
#pragma once
#include <string>
#include <vector>
#include "timeline.hpp"

namespace rmtn {
namespace media {

struct AudioIssue {
    double time = 0;             // seconds into the composition
    std::string what;
};
struct AudioReport {
    double loudness = 0;         // integrated, LUFS (-infinity: silent)
    double truePeak = 0;         // dBTP
    std::vector<AudioIssue> issues;     // in time order
};
struct CheckOptions {
    double maxSilence = 3;       // seconds of near silence before it is reported
    double silenceDb = -50;
    double maxCharsPerSecond = 20;      // captions faster than this are hard to read
    double minCueSeconds = 0.7;
};

// Looks for: voice lines that overlap or are cut off, long silences, captions that are too
// fast, too short, overlapping, past the end or over no voice, a full-scale mix and a
// missed loudness target. Captions are those of `c.subtitles`.
AudioReport checkAudio(const Comp& c, const CheckOptions& options = {}, int rate = 48000);

} // namespace media
} // namespace rmtn
