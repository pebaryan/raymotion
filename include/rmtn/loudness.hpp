// rmtn/loudness.hpp -- mastering for the soundtrack: integrated loudness as ITU-R BS.1770
// (what ffmpeg's ebur128 reports), true peak, and a look-ahead limiter. All audio is
// interleaved stereo float. Set `Comp::mix.loudness` to have mixAudio apply them.
#pragma once
#include <vector>

namespace rmtn {
namespace media {

// Gated integrated loudness in LUFS; -infinity when there is nothing to measure.
double integratedLoudness(const std::vector<float>& stereo, int rate);
// The highest level between the samples too (4x oversampled), in dBTP; -infinity for silence.
double truePeakDb(const std::vector<float>& stereo, int rate);
// Turns the level down around peaks so that the true peak stays under `ceilingDb`.
void limitPeaks(std::vector<float>& stereo, int rate, double ceilingDb);

struct Mastered {
    double before = 0, after = 0;    // LUFS
    double peak = 0;                 // dBTP after
    double gainDb = 0;               // applied before limiting
};
// Gains `stereo` to `targetLufs` and limits it to `ceilingDb`. Limiting takes some loudness
// away, so the gain is corrected a few times; very peaky material can still end up under
// the target (see `after`). Silence is left alone.
Mastered normalizeLoudness(std::vector<float>& stereo, int rate, double targetLufs, double ceilingDb = -1.5);

} // namespace media
} // namespace rmtn
