// voice-mix-demo -- the same voice and music summed, then ducked and mastered; then audiocheck.
// Brief: docs/voice-mix-demo-brief.md. Run from the repository folder:
//   raymotion render voice-mix-demo --script examples/scripts/voice_mix_demo.cpp
#include "rmtn/raymotion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>

using namespace rmtn;

namespace {

const Color INK{ 242, 244, 255, 255 }, DIM{ 242, 244, 255, 90 }, AMBER{ 255, 210, 122, 255 }, TEAL{ 58, 214, 197, 255 },
    MUSIC{ 157, 140, 255, 255 }, FAULT{ 255, 107, 107, 255 };
const char* VO1 = "assets/vo/parallella/06-bridge.wav";
const char* VO2 = "assets/vo/parallella/07-arm.wav";
const char* DIR = "out/demo-audio";
constexpr int RATE = 48000, COLS = 440;
constexpr double PART = 9.0, BROKEN_AT = 2 * PART, END_AT = BROKEN_AT + 7, TOTAL = END_AT + 2.6;

std::string out(const char* name) { return std::string(DIR) + "/" + name; }

// A soft chord bed: three detuned partial stacks per chord, two chords. Pure function of t.
std::vector<float> bed() {
    const double chords[2][3] = { { 130.81, 164.81, 196.00 }, { 110.00, 146.83, 174.61 } };
    std::vector<float> x((size_t)(PART * RATE) * 2);
    for (size_t i = 0; i < x.size() / 2; i++) {
        const double t = (double)i / RATE;
        const auto& chord = chords[(int)(t / 2.25) % 2];
        const double inside = std::fmod(t, 2.25), env = std::min({ 1.0, inside / 0.12, (2.25 - inside) / 0.12 });
        double l = 0, r = 0;
        for (double f : chord)
            for (int h = 1; h <= 4; h++) {
                l += std::sin(6.283185307179586 * f * h * t) / (h * h);
                r += std::sin(6.283185307179586 * f * 1.003 * h * t) / (h * h);
            }
        x[2 * i] = (float)(l * env * 0.085);
        x[2 * i + 1] = (float)(r * env * 0.085);
    }
    return x;
}

// Both voice lines over the bed, as a composition of its own.
Comp part(bool voiceOn, bool musicOn, bool duck, bool master) {
    Comp c;
    c.fps = 30;
    c.duration = (int)(PART * 30);
    media::AudioOptions music;
    music.bus = AudioBus::Music;
    music.fadeIn = 0.4;
    music.fadeOut = 0.8;
    media::audio(addRoot(c.roots, 0, c.duration), out("bed.wav"), music);
    media::AudioOptions voice;
    voice.bus = AudioBus::Voice;
    media::audio(addRoot(c.roots, 36, 130), VO1, voice);
    media::audio(addRoot(c.roots, 162, 108), VO2, voice);
    c.mix.voice = voiceOn ? 0.7f : 0.f;                      // headroom: the plain sum must not clip
    c.mix.music = musicOn ? 0.9f : 0.f;
    if (duck) c.mix.duckDb = -12;
    if (master) c.mix.loudness = -14;
    return c;
}

// The broken time line of chapter 3: two lines that overlap, then one with too little room.
Comp broken() {
    Comp c;
    c.fps = 30;
    c.duration = 240;
    media::AudioOptions voice;
    voice.bus = AudioBus::Voice;
    media::audio(addRoot(c.roots, 15, 130), VO1, voice);
    media::audio(addRoot(c.roots, 90, 108), VO2, voice);
    media::audio(addRoot(c.roots, 210, 30), VO1, voice);
    auto captions = std::make_shared<sub::Track>();
    captions->cues = { { 6.0, 6.4, "Fifty-nine tokens.", false } };
    c.subtitles = captions;
    return c;
}

std::vector<float> columns(const std::vector<float>& x) {
    std::vector<float> c(COLS, 0.f);
    const size_t n = x.size() / 2;
    for (int i = 0; i < COLS; i++)
        for (size_t k = n * i / COLS; k < n * (i + 1) / COLS; k++) c[i] = std::max(c[i], std::fabs(x[2 * k]));
    return c;
}

struct Take {
    std::vector<float> voice, music;
    double lufs = 0, peak = 0;
};
struct Data {
    Take plain, ducked;
    media::AudioReport report;
    std::vector<media::PlacedClip> clips;
    Comp broken;
};

void text(const Ctx& c, const std::string& s, float x, float y, float size, Color col, bool bold = false) {
    dr::text(fonts::ui(bold), c, s.c_str(), { x, y }, size, 0, col);
}
float appear(int t, double at) { return (float)std::clamp((t / 30.0 - at) / 0.25, 0.0, 1.0); }

void wave(const Ctx& c, const std::vector<float>& col, float mid, Color color, double played) {
    for (int i = 0; i < COLS; i++) {
        const float h = std::max(2.f, col[i] * 300);
        Color k = color;
        if (i / (double)COLS > played) k.a = 90;
        dr::rect(c, 80 + i * 4.0f, mid - h, 3, h * 2, k);
    }
}

void mixChapter(const Take& take, const char* title, const char* sub, const Ctx& c, int t) {
    const double played = (t / 30.0 - 0.6) / PART;             // the sound starts 0.6 s in
    Ctx head = c; head.a *= appear(t, 0.1);
    text(head, title, 80, 60, 52, INK, true);
    text(head, sub, 80, 135, 30, AMBER);
    Ctx body = c; body.a *= appear(t, 0.3);
    text(body, "voice", 80, 230, 30, TEAL);
    wave(body, take.voice, 380, TEAL, played);
    text(body, "music", 80, 545, 30, MUSIC);
    wave(body, take.music, 695, MUSIC, played);
    if (played >= 0 && played <= 1) dr::rect(body, 80 + (float)played * 1760, 240, 4, 560, INK);
    char b[96];
    std::snprintf(b, sizeof b, "%.1f LUFS    true peak %.1f dBTP", take.lufs, take.peak);
    text(body, b, 80, 920, 44, INK, true);
}

void checkChapter(const Data& d, const Ctx& c, int t) {
    text(c, "A time line broken on purpose", 80, 60, 52, INK, true);
    // the scale must hold the part of each file that was cut off, or the red bars understate it
    double seconds = d.broken.duration / 30.0;
    for (const media::PlacedClip& p : d.clips) seconds = std::max(seconds, p.end + p.fileEnd - p.stoppedAt);
    int row = 0;
    for (const media::PlacedClip& p : d.clips) {
        const float x = 80 + (float)(p.start / seconds) * 1760, w = (float)((p.end - p.start) / seconds) * 1760;
        const float y = 180 + row * 74.f;
        dr::rect(c, x, y, w, 52, TEAL);
        const float lost = (float)((p.fileEnd - p.stoppedAt) / seconds) * 1760;
        if (lost > 2) dr::rect(c, x + w, y, lost, 52, FAULT);
        const std::string name = std::filesystem::path(p.clip->file).filename().string();
        text(c, name, x + 14, y + 10, 30, { 17, 19, 27, 255 }, true);
        row = (row + 1) % 2;
    }
    Ctx cmd = c; cmd.a *= appear(t, 1.0);
    text(cmd, "raymotion audiocheck", 80, 390, 36, AMBER, true);
    float y = 460;
    double at = 1.5;
    for (const media::AudioIssue& i : d.report.issues) {
        Ctx line = c; line.a *= appear(t, at);
        char b[32];
        std::snprintf(b, sizeof b, "%.2fs", i.time);
        text(line, b, 80, y, 32, DIM);
        text(line, i.what, 240, y, 32, FAULT);
        y += 56;
        at += 0.6;
    }
}

void endCard(const Ctx& c, int t) {
    const char* lines[] = { "c.mix.duckDb = -12;", "c.mix.loudness = -14;", "raymotion audiocheck <name>" };
    for (int i = 0; i < 3; i++) {
        Ctx a = c; a.a *= appear(t, 0.1 + 0.4 * i);
        const float w = dr::measure(fonts::ui(true), lines[i], 48, 0).x;
        text(a, lines[i], (1920 - w) / 2, 420 + i * 100.f, 48, TEAL, true);
    }
}

} // namespace

void registerComps(Registry& comps) {
    Comp c;
    c.name = "voice-mix-demo";
    c.background = { 17, 19, 27, 255 };
    c.duration = (int)std::lround(TOTAL * 30);
    c.assets = [](const Comp&, const Json&) {
        std::filesystem::create_directories(DIR);
        media::writeWav(out("bed.wav"), bed(), RATE);
        media::writeWav(out("plain.wav"), media::mixAudio(part(true, true, false, false), RATE), RATE);
        media::writeWav(out("ducked.wav"), media::mixAudio(part(true, true, true, true), RATE), RATE);
    };
    c.build = [](Comp& comp, const Json&) {
        comp.roots.clear();
        if (!std::filesystem::exists(out("ducked.wav"))) return;          // `list` before any render
        auto d = std::make_shared<Data>();
        auto measure = [](Take& take, const char* file, bool duck) {
            // the music as the listener gets it before mastering: the mix with the voice taken out
            std::vector<float> all = media::mixAudio(part(true, true, duck, false), RATE);
            const std::vector<float> voice = media::mixAudio(part(true, false, false, false), RATE);
            for (size_t i = 0; i < all.size(); i++) all[i] -= voice[i];
            take.voice = columns(voice);
            take.music = columns(all);
            const std::vector<float> heard = media::decodeAudio(out(file), RATE);
            take.lufs = media::integratedLoudness(heard, RATE);
            take.peak = media::truePeakDb(heard, RATE);
        };
        measure(d->plain, "plain.wav", false);
        measure(d->ducked, "ducked.wav", true);
        d->broken = broken();
        d->report = media::checkAudio(d->broken);
        d->clips = media::placedClips(d->broken);

        media::audio(addRoot(comp.roots, 18, (int)(PART * 30) - 18), out("plain.wav"));
        media::audio(addRoot(comp.roots, (int)(PART * 30) + 18, (int)(PART * 30) - 18), out("ducked.wav"));
        media::AudioOptions quiet;
        quiet.bus = AudioBus::Music;
        quiet.volume = 0.35f;
        quiet.loop = true;
        quiet.fadeIn = 0.5;
        quiet.fadeOut = 1.2;
        media::audio(addRoot(comp.roots, (int)(BROKEN_AT * 30), comp.duration - (int)(BROKEN_AT * 30)), out("bed.wav"), quiet);
        addRoot(comp.roots, 0, (int)(PART * 30))->fn = [d](const Ctx& ctx, int t) {
            mixChapter(d->plain, "Voice and music, summed", "no ducking, no loudness target", ctx, t);
        };
        addRoot(comp.roots, (int)(PART * 30), (int)(PART * 30))->fn = [d](const Ctx& ctx, int t) {
            mixChapter(d->ducked, "Ducked and mastered", "mix.duckDb = -12    mix.loudness = -14", ctx, t);
        };
        addRoot(comp.roots, (int)(BROKEN_AT * 30), (int)((END_AT - BROKEN_AT) * 30))->fn =
            [d](const Ctx& ctx, int t) { checkChapter(*d, ctx, t); };
        addRoot(comp.roots, (int)(END_AT * 30), comp.duration - (int)(END_AT * 30))->fn = endCard;
    };
    comps.push_back(std::move(c));
}
