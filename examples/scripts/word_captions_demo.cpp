// word-captions-demo -- captions timed by guessing against captions timed by the words.
// Brief: docs/word-captions-demo-brief.md. Run from the repository folder:
//   raymotion render word-captions-demo --script examples/scripts/word_captions_demo.cpp
#include "rmtn/raymotion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

using namespace rmtn;

namespace {

const Color INK{ 242, 244, 255, 255 }, DIM{ 242, 244, 255, 90 }, AMBER{ 255, 210, 122, 255 }, TEAL{ 58, 214, 197, 255 };
const char* VO = "assets/vo/parallella/";

struct Data {
    std::vector<sub::Word> first;      // clip-local seconds
    std::vector<double> guessed;       // when the letter-count rule lights each word
    std::vector<float> wave;           // peak per column
    double firstLength = 0, secondLength = 0;
    sub::Track second;                 // composition seconds
    int cut = 0, end = 0;              // frames
};
constexpr double VOICE_AT = 1.2;
constexpr int WAVE_X = 80, WAVE_W = 1760;

void text(const Ctx& c, const std::string& s, float x, float y, float size, Color col, bool bold = false) {
    dr::text(fonts::ui(bold), c, s.c_str(), { x, y }, size, 0, col);
}
float width(const std::string& s, float size, bool bold = false) {
    return dr::measure(fonts::ui(bold), s.c_str(), size, 0).x;
}
float appear(int t, double at) { return (float)std::clamp((t / 30.0 - at) / 0.25, 0.0, 1.0); }

// The sentence with words lit up to `lit`, the latest one underlined. Wraps at the margins.
void sentence(const Ctx& c, const std::vector<sub::Word>& words, int lit, float y, Color col) {
    float x = WAVE_X;
    for (size_t i = 0; i < words.size(); i++) {
        const float w = width(words[i].text, 44, true);
        if (x + w > WAVE_X + WAVE_W) { x = WAVE_X; y += 62; }
        text(c, words[i].text, x, y, 44, (int)i <= lit ? col : DIM, true);
        if ((int)i == lit) dr::rect(c, x, y + 52, w, 5, col);
        x += w + 16;
    }
}

void compare(const Data& d, const Ctx& c, int t) {
    const double now = t / 30.0 - VOICE_AT;                     // seconds into the clip
    Ctx head = c; head.a *= appear(t, 0.3);
    text(head, "When does each word light up?", 80, 70, 52, INK, true);

    Ctx wave = c; wave.a *= appear(t, 0.5);
    const float mid = 330, height = 130;
    for (int i = 0; i < (int)d.wave.size(); i++) {
        const float h = std::max(2.f, d.wave[i] * height);
        const bool past = (i / (double)d.wave.size()) * d.firstLength <= now;
        dr::rect(wave, WAVE_X + i * (float)WAVE_W / d.wave.size(), mid - h, 3, h * 2, past ? INK : DIM);
    }
    int said = -1, guess = -1;
    for (size_t i = 0; i < d.first.size(); i++) {
        if (d.first[i].start <= now) said = (int)i;
        if (d.guessed[i] <= now) guess = (int)i;
    }
    auto at = [&](double s) { return WAVE_X + (float)(s / d.firstLength) * WAVE_W; };
    if (said >= 0) {
        // where each rule puts the start of the word being said
        dr::rect(wave, at(d.first[said].start), mid - height - 26, 5, height * 2 + 52, TEAL);
        dr::rect(wave, at(d.guessed[said]), mid - height - 26, 5, height * 2 + 52, AMBER);
    }

    Ctx rows = c; rows.a *= appear(t, 0.7);
    text(rows, "guessed from letter counts", 80, 525, 30, AMBER);
    sentence(rows, d.first, guess, 570, AMBER);
    text(rows, "from word times", 80, 755, 30, TEAL);
    sentence(rows, d.first, said, 800, TEAL);

    if (said >= 0) {
        const double off = d.guessed[said] - d.first[said].start;
        char b[96];
        std::snprintf(b, sizeof b, "\"%s\": the guess is %.2f s %s", d.first[said].text.c_str(), std::fabs(off),
                      off < 0 ? "early" : "late");
        text(rows, b, 80, 975, 36, INK);
    }
}

void cues(const Data& d, const Ctx& c, int t) {
    const double now = (t + d.cut) / 30.0;                      // composition seconds
    text(c, "Cues built from the words", 80, 70, 52, INK, true);
    text(c, "word-captions-demo.srt", 80, 170, 30, TEAL);
    float y = 225;
    int n = 1;
    for (const sub::Cue& q : d.second.cues) {
        if (q.start > now) break;
        sub::Track one;
        one.cues = { q };
        std::string block = sub::toSrt(one);
        block.replace(0, block.find('\n'), std::to_string(n++));
        for (size_t a = 0; a < block.size();) {
            const size_t e = block.find('\n', a);
            const std::string line = block.substr(a, e - a);
            if (!line.empty()) { text(c, line, 80, y, 28, line.find("-->") != std::string::npos ? DIM : INK); y += 36; }
            a = e + 1;
        }
        y += 16;
    }
    if (const sub::Cue* q = d.second.at(now)) {
        sub::Style style = sub::defaultStyle();
        style.upcoming = { 242, 244, 255, 90 };
        style.text.color = TEAL;
        style.bottom = 110;
        sub::draw(c, *q, now, style);
    }
}

void endCard(const Ctx& c, int t) {
    const char* lines[] = { "python tools/align_words.py lines.json", "sub::fromWords(words)", "github.com/pebaryan/raymotion" };
    for (int i = 0; i < 3; i++) {
        Ctx a = c; a.a *= appear(t, 0.1 + 0.4 * i);
        text(a, lines[i], (1920 - width(lines[i], 48, i < 2)) / 2, 420 + i * 100.f, 48, i < 2 ? TEAL : INK, i < 2);
    }
}

} // namespace

void registerComps(Registry& comps) {
    Comp c;
    c.name = "word-captions-demo";
    c.background = { 17, 19, 27, 255 };
    c.duration = 600;
    c.build = [](Comp& comp, const Json&) {
        auto d = std::make_shared<Data>();
        const std::string json = std::string(VO) + "words.snapped.json";
        const std::string a = std::string(VO) + "02-machine.wav", b = std::string(VO) + "03-problem.wav";
        d->first = sub::loadWords(json, "02-machine.wav");
        const std::vector<float>& pcm = media::decodeAudio(a, 48000);
        d->firstLength = pcm.size() / 2 / 48000.0;
        d->secondLength = media::decodeAudio(b, 48000).size() / 2 / 48000.0;
        for (int i = 0; i < 440; i++) {
            const size_t lo = pcm.size() / 2 * i / 440, hi = pcm.size() / 2 * (i + 1) / 440;
            float top = 0;
            for (size_t k = lo; k < hi; k++) top = std::max(top, std::fabs(pcm[k * 2]));
            d->wave.push_back(top);
        }
        float loudest = 0;
        for (float v : d->wave) loudest = std::max(loudest, v);
        for (float& v : d->wave) v /= std::max(0.01f, loudest);
        // The rule sub::draw applies to a cue without word times: a word lights when the
        // share of characters "spoken" reaches its middle.
        const double from = d->first.front().start, span = d->first.back().end - from;
        double total = 0;
        for (const auto& w : d->first) total += w.text.size() + 1;
        double before = 0;
        for (const auto& w : d->first) {
            d->guessed.push_back(from + span * (before + w.text.size() / 2.0) / total);
            before += w.text.size() + 1;
        }
        d->cut = (int)std::ceil((VOICE_AT + d->firstLength + 0.8) * 30);
        const double secondAt = d->cut / 30.0 + 0.5;
        d->second = sub::fromWords(sub::loadWords(json, "03-problem.wav", secondAt));
        d->end = d->cut + (int)std::ceil((0.5 + d->secondLength + 0.4) * 30);
        comp.duration = d->end + 72;

        // the sidecar and the checks see both lines
        sub::Track all = sub::fromWords(sub::loadWords(json, "02-machine.wav", VOICE_AT));
        all.append(d->second);
        comp.subtitles = std::make_shared<const sub::Track>(all);

        comp.roots.clear();
        media::AudioOptions voice;
        voice.bus = AudioBus::Voice;
        media::audio(addRoot(comp.roots, (int)std::lround(VOICE_AT * 30), (int)std::ceil(d->firstLength * 30) + 1), a, voice);
        media::audio(addRoot(comp.roots, (int)std::lround(secondAt * 30), (int)std::ceil(d->secondLength * 30) + 1), b, voice);
        addRoot(comp.roots, 0, d->cut)->fn = [d](const Ctx& ctx, int t) { compare(*d, ctx, t); };
        addRoot(comp.roots, d->cut, d->end - d->cut)->fn = [d](const Ctx& ctx, int t) { cues(*d, ctx, t); };
        addRoot(comp.roots, d->end, 72)->fn = endCard;
    };
    comps.push_back(std::move(c));
}
