// audio_tests.cpp -- captions from word times, BS.1770 loudness (checked against ffmpeg's
// ebur128 when ffmpeg is there), true peak and the limiter, the mixer's groups, ducking and
// fades, and checkAudio. No window.
#include "rmtn/raymotion.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

using namespace rmtn;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static bool near(double a, double b, double tol = 1e-6) { return std::fabs(a - b) <= tol; }
static const double kTau = 6.283185307179586;

static std::vector<float> tone(double seconds, double amp, double hz = 997, int rate = 48000, double phase = 0) {
    std::vector<float> x((size_t)(seconds * rate) * 2);
    for (size_t i = 0; i < x.size() / 2; i++) x[2 * i] = x[2 * i + 1] = (float)(amp * std::sin(kTau * hz * i / rate + phase));
    return x;
}
static double rms(const std::vector<float>& x, double from, double to, int rate = 48000) {
    double sum = 0;
    const size_t a = (size_t)(from * rate) * 2, b = std::min(x.size(), (size_t)(to * rate) * 2);
    for (size_t i = a; i < b; i++) sum += (double)x[i] * x[i];
    return std::sqrt(sum / std::max<size_t>(1, b - a));
}

// ---------------------------------------------------------------- captions
static void captionsFromWords(const fs::path& dir) {
    std::vector<sub::Word> words;
    double at = 1;
    auto say = [&](const std::string& text, double pauseAfter = 0.05) {
        words.push_back({ text, at, at + 0.3 });
        at += 0.3 + pauseAfter;
    };
    for (const char* w : { "We", "built", "a", "very", "small", "machine", "for", "reading", "old", "punched" }) say(w);
    say("cards.", 0.1);                                   // a sentence ends
    say("It"); say("works", 1.5);                         // a long pause
    say("well.");
    sub::CueOptions o;
    o.maxChars = 30;
    const sub::Track t = sub::fromWords(words, o);
    CHECK(t.cues.size() == 3);
    CHECK(t.cues[0].words.size() == 11 && t.cues[1].words.size() == 2 && t.cues[2].words.size() == 1);
    // Two balanced lines, none over the limit.
    const std::string& first = t.cues[0].text;
    const size_t br = first.find('\n');
    CHECK(br != std::string::npos && first.find('\n', br + 1) == std::string::npos);
    CHECK(br <= 30 && first.size() - br - 1 <= 30 && std::abs((int)br - (int)(first.size() - br - 1)) <= 8);
    CHECK(near(t.cues[0].start, 1) && t.cues[0].end <= t.cues[1].start + 1e-9);
    CHECK(t.cues[2].end - t.cues[2].start >= 1.0 - 1e-9);  // the minimum time on screen
    CHECK(near(t.when("punched cards"), words[9].start));
    CHECK(near(t.when("it works"), words[11].start));
    CHECK(near(t.shifted(2).when("well"), words[13].start + 2));
    sub::Track both = t;
    both.append(t.shifted(100));
    CHECK(both.cues.size() == 6 && near(both.when("well", 50), words[13].start + 100));
    CHECK(sub::toVtt(t).rfind("WEBVTT\n\n1\n00:00:01.000 --> ", 0) == 0);
    CHECK(sub::parse(sub::toVtt(t)).cues.size() == 3);

    // A full cue breaks at its last comma.
    std::vector<sub::Word> list;
    int i = 0;
    for (const char* w : { "alpha", "bravo", "charlie,", "delta", "echo", "foxtrot", "golf", "hotel" }) {
        list.push_back({ w, i * 0.4, i * 0.4 + 0.35 });
        i++;
    }
    o.maxChars = 20; o.maxLines = 1;
    const sub::Track cut = sub::fromWords(list, o);
    CHECK(cut.cues.size() >= 2 && cut.cues[0].text == "alpha bravo charlie,");
    CHECK(sub::fromWords({}).cues.empty());

    std::ofstream(dir / "words.json", std::ios::binary) << R"({"a.wav": [["Hello", 0.5, 0.9], ["there.", 1.0, 1.4]]})";
    const auto loaded = sub::loadWords((dir / "words.json").string(), "a.wav", 10);
    CHECK(loaded.size() == 2 && loaded[1].text == "there." && near(loaded[1].start, 11));
    bool threw = false;
    try { sub::loadWords((dir / "words.json").string(), "b.wav"); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);
}

// ---------------------------------------------------------------- loudness
static double ffmpegLoudness(const std::string& wav) {
    const std::string ff = media::ffmpeg();
    if (ff.empty()) return NAN;
    std::string cmd = "\"" + ff + "\" -hide_banner -nostats -i \"" + wav + "\" -af ebur128 -f null - 2>&1";
#ifdef _WIN32
    cmd = "\"" + cmd + "\"";
    FILE* p = _popen(cmd.c_str(), "r");
#else
    FILE* p = popen(cmd.c_str(), "r");
#endif
    if (!p) return NAN;
    std::string out;
    char buf[512];
    while (fgets(buf, sizeof buf, p)) out += buf;
#ifdef _WIN32
    _pclose(p);
#else
    pclose(p);
#endif
    const size_t k = out.rfind("I:");                     // the summary comes last
    return k == std::string::npos ? NAN : std::atof(out.c_str() + k + 2);
}

static void loudness(const fs::path& dir) {
    // A 997 Hz stereo sine reads its own peak level in LUFS.
    CHECK(near(media::integratedLoudness(tone(3, 0.1), 48000), -20, 0.1));
    CHECK(near(media::integratedLoudness(tone(3, 0.1, 997, 44100), 44100), -20, 0.1));
    CHECK(std::isinf(media::integratedLoudness(std::vector<float>(96000, 0.f), 48000)));
    CHECK(std::isinf(media::integratedLoudness({}, 48000)));
    // Silence after the tone is gated out.
    std::vector<float> gated = tone(3, 0.1);
    gated.resize(gated.size() * 4, 0.f);
    CHECK(near(media::integratedLoudness(gated, 48000), -20, 0.3));
    // A sine at rate/4, 45 degrees off the samples: they read 3 dB under the true peak.
    CHECK(near(media::truePeakDb(tone(1, 0.5, 12000, 48000, kTau / 8), 48000), -6.02, 0.25));

    // Uneven material: a low tone, noise bursts and a quiet stretch.
    std::vector<float> x = tone(6, 0.15, 90);
    for (size_t i = 0; i < x.size() / 2; i++) {
        const double s = i / 48000.0;
        const float n = (rnd01((int)i, 7) - 0.5f) * (std::fmod(s, 1.0) < 0.3 ? 0.5f : 0.02f);
        x[2 * i] += n;
        x[2 * i + 1] = x[2 * i + 1] * 0.5f - n;
        if (s > 4) { x[2 * i] *= 0.1f; x[2 * i + 1] *= 0.1f; }
    }
    const std::string wav = (dir / "noise.wav").string();
    CHECK(media::writeWav(wav, x, 48000));
    const double theirs = ffmpegLoudness(wav);
    if (std::isnan(theirs)) std::puts("no ffmpeg: ebur128 comparison skipped");
    else CHECK(near(media::integratedLoudness(x, 48000), theirs, 0.15));

    std::vector<float> quiet = tone(4, 0.03);
    media::Mastered m = media::normalizeLoudness(quiet, 48000, -14, -1.5);
    CHECK(near(m.after, -14, 0.15) && near(media::integratedLoudness(quiet, 48000), -14, 0.15) && m.peak <= -1.45);
    // Spikes force the limiter to work; the ceiling holds between the samples too.
    std::vector<float> spiky = tone(4, 0.05);
    for (size_t i = 4800; i + 40 < spiky.size() / 2; i += 9600)
        for (size_t k = 0; k < 20; k++) spiky[2 * (i + k)] = spiky[2 * (i + k) + 1] = k % 4 < 2 ? 0.7f : -0.7f;
    m = media::normalizeLoudness(spiky, 48000, -14, -1.5);
    CHECK(media::truePeakDb(spiky, 48000) <= -1.4);
    CHECK(near(m.after, -14, 0.6));
    std::vector<float> silent(96000, 0.f);
    media::normalizeLoudness(silent, 48000, -14);
    CHECK(rms(silent, 0, 1) == 0);
}

// ---------------------------------------------------------------- mixing and checks
struct Sounds { std::string voice, music; };

static Comp scene(const Sounds& s, int voiceAt = 60) {
    Comp c;
    c.fps = 30;
    c.duration = 180;                                     // 6 s
    media::AudioOptions m;
    m.bus = AudioBus::Music;
    media::audio(addRoot(c.roots, 0, 180), s.music, m);
    media::AudioOptions v;
    v.bus = AudioBus::Voice;
    media::audio(addRoot(c.roots, voiceAt, 90), s.voice, v);   // 2 s of voice from 2 s
    return c;
}

static void mixing(const Sounds& s) {
    Comp plain = scene(s);
    const std::vector<float> base = media::mixAudio(plain);
    const std::vector<float>& music = media::decodeAudio(s.music, 48000);
    CHECK(near(rms(base, 0.5, 1.5), rms(music, 0.5, 1.5), 1e-4));
    CHECK(rms(base, 2.5, 3.5) > rms(music, 2.5, 3.5) * 1.5);

    Comp grouped = scene(s);
    grouped.mix.voice = 0;
    grouped.mix.music = 0.5f;
    CHECK(near(rms(media::mixAudio(grouped), 2.5, 3.5), rms(music, 2.5, 3.5) * 0.5, 1e-4));

    Comp ducked = scene(s);
    ducked.mix.duckDb = -12;
    ducked.mix.voice = 0;                                 // silent voice: no ducking
    CHECK(near(rms(media::mixAudio(ducked), 2.5, 3.5), rms(music, 2.5, 3.5), 1e-4));
    ducked.mix.voice = 1;
    Comp voiceOnly = scene(s);
    voiceOnly.mix.music = 0;
    const std::vector<float> d = media::mixAudio(ducked), v = media::mixAudio(voiceOnly);
    std::vector<float> under = d;
    for (size_t i = 0; i < under.size(); i++) under[i] -= v[i];
    CHECK(near(rms(under, 2.5, 3.5), rms(music, 2.5, 3.5) * std::pow(10.0, -12 / 20.0), 2e-3));
    CHECK(near(rms(d, 0.5, 1.5), rms(music, 0.5, 1.5), 1e-4));          // before the attack
    CHECK(near(rms(d, 5.0, 5.9), rms(music, 5.0, 5.9), 1e-4));          // after the release
    CHECK(rms(under, 1.9, 1.99) < rms(music, 1.9, 1.99) * 0.6);         // already down at the onset

    Comp faded = scene(s);
    faded.mix.voice = 0;
    faded.roots[0]->audio[0].fadeIn = 1;
    faded.roots[0]->audio[0].fadeOut = 1;
    const std::vector<float> f = media::mixAudio(faded);
    CHECK(rms(f, 0, 0.05) < rms(music, 0, 0.05) * 0.1 && rms(f, 5.95, 6) < rms(music, 5.95, 6) * 0.1);
    CHECK(near(rms(f, 2, 4), rms(music, 2, 4), 1e-4));

    Comp loud = scene(s);
    loud.mix.loudness = -14;
    const std::vector<float> l = media::mixAudio(loud);
    CHECK(near(media::integratedLoudness(l, 48000), -14, 0.3) && media::truePeakDb(l, 48000) <= -1.4);
}

static bool has(const media::AudioReport& r, const std::string& text) {
    for (const auto& i : r.issues)
        if (i.what.find(text) != std::string::npos) return true;
    return false;
}

static void checks(const Sounds& s) {
    Comp clean = scene(s);
    auto track = std::make_shared<sub::Track>();
    track->cues = { { 2.2, 3.8, "Said aloud.", false } };
    clean.subtitles = track;
    const media::AudioReport ok = media::checkAudio(clean);
    for (const auto& i : ok.issues) std::fprintf(stderr, "unexpected: %.2f %s\n", i.time, i.what.c_str());
    CHECK(ok.issues.empty() && std::isfinite(ok.loudness));

    Comp bad = scene(s, 120);                             // 2 s of voice with 2 s left, then more
    media::AudioOptions v;
    v.bus = AudioBus::Voice;
    media::audio(addRoot(bad.roots, 150, 30), s.voice, v);     // overlaps, and loses half
    bad.roots[0]->audio[0].volume = 0;                         // no music: 4 s of silence
    auto cues = std::make_shared<sub::Track>();
    cues->cues = { { 0.5, 1.5, "Nobody says this.", false },
                   { 4.0, 4.3, "Gone.", false },
                   { 4.4, 5.4, "Far too many characters for one short second on screen.", false },
                   { 5.0, 8.0, "Late.", false } };
    bad.subtitles = cues;
    const media::AudioReport r = media::checkAudio(bad);
    CHECK(has(r, "voice lines overlap"));
    CHECK(has(r, "voice line cut off"));
    CHECK(has(r, "silent for 4"));
    CHECK(has(r, "while no voice is heard"));
    CHECK(has(r, "shows for only"));
    CHECK(has(r, "characters per second"));
    CHECK(has(r, "overlaps the next one"));
    CHECK(has(r, "ends after the composition"));
    for (size_t i = 1; i < r.issues.size(); i++) CHECK(r.issues[i - 1].time <= r.issues[i].time);

    Comp empty;
    empty.fps = 30;
    empty.duration = 30;
    CHECK(media::checkAudio(empty).issues.empty());
}

int main() {
    const fs::path dir = fs::temp_directory_path() / "raymotion-audio-test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const Sounds s{ (dir / "voice.wav").string(), (dir / "music.wav").string() };
    CHECK(media::writeWav(s.voice, tone(2, 0.4, 300), 48000));
    CHECK(media::writeWav(s.music, tone(6, 0.2, 150), 48000));
    captionsFromWords(dir);
    loudness(dir);
    mixing(s);
    checks(s);
    fs::remove_all(dir, ec);
    std::printf("audio tests: %d failures\n", failures);
    return failures ? 1 : 0;
}
