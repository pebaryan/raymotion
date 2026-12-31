// cli.cpp -- raymotion command line: list | preview | render | still
#include "rmtn/audiocheck.hpp"
#include "rmtn/subtitles.hpp"
#include "rmtn/cli.hpp"
#include "rmtn/script.hpp"
#include <raylib.h>
#include <rlgl.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <optional>
#include "rmtn/timeline.hpp"
#include "rmtn/draw.hpp"
#include "rmtn/synth.hpp"
#include "rmtn/icons.hpp"
#include "rmtn/preview.hpp"
#include "rmtn/render.hpp"
#include "rmtn/frame_stream.hpp"
#include "rmtn/media.hpp"
#include "rmtn/prefab.hpp"
#include "rmtn/flags.hpp"
#include "rmtn/geomap.hpp"
#include "rmtn/rig.hpp"
#include "rmtn/flora.hpp"
#include "rmtn/weather_prefabs.hpp"

#ifdef _WIN32
#define popen _popen
#define pclose _pclose
#endif
#ifndef _WIN32
#include <csignal>
#endif

namespace rmtn {
std::optional<int> runNativeCpp(int argc, const char** argv);
namespace {

const int AUDIO_RATE = 48000;

// Preview sound: the mixed soundtrack streamed from a cursor. While it plays the playhead
// follows the audio clock, so picture and sound stay together.
class PreviewAudio {
public:
    bool start(std::vector<float> mix) {
        mix_ = std::move(mix);
        InitAudioDevice();
        if (!IsAudioDeviceReady()) return false;
        stream_ = LoadAudioStream(AUDIO_RATE, 32, 2);
        SetAudioStreamCallback(stream_, feed);
        PlayAudioStream(stream_);
        on_ = true;
        return true;
    }
    bool active() const { return on_; }
    bool playing() const { return playing_; }
    void play(bool p) { playing_ = p; }
    void seek(double seconds) { cursor_ = (long long)std::llround(seconds * AUDIO_RATE); }
    double seconds() const { return (double)cursor_ / AUDIO_RATE; }
    void stop() {
        if (!on_) return;
        playing_ = false;
        UnloadAudioStream(stream_);
        CloseAudioDevice();
        on_ = false;
    }
private:
    static void feed(void* out, unsigned int frames) {     // audio thread
        float* o = (float*)out;
        const long long n = (long long)(mix_.size() / 2);
        long long from = cursor_.load(), c = from;
        for (unsigned int i = 0; i < frames; i++) {
            if (!playing_ || n == 0) { o[2 * i] = o[2 * i + 1] = 0; continue; }
            if (c >= n || c < 0) c = 0;                       // the preview loops
            o[2 * i] = mix_[(size_t)c * 2];
            o[2 * i + 1] = mix_[(size_t)c * 2 + 1];
            c++;
        }
        cursor_.compare_exchange_strong(from, c);            // a seek meanwhile wins
    }
    static inline std::vector<float> mix_;
    static inline std::atomic<long long> cursor_{ 0 };
    static inline std::atomic<bool> playing_{ false };
    AudioStream stream_{};
    bool on_ = false;
};

void drawFrame(Comp& c,int frame,Canvas& canvas){
    presentFrame(c,frame,canvas);
    ClearBackground(BLACK);
    DrawTexturePro(canvas.output().texture,{0,0,(float)c.w,-(float)c.h},
                   fitCanvas(c.w,c.h,GetScreenWidth(),GetScreenHeight()), {0,0},0,WHITE);
}

// Supersampling factor: --ss overrides the composition; drafts and custom renderers use 1.
int canvasScale(const Comp& c,const char* ssArg,bool draft){
    if (c.render || draft) return 1;
    return ssArg ? atoi(ssArg) : c.supersample;
}

void closeCanvas(Canvas& canvas){
    canvas.unload();
    shutdownGraphics();
    CloseWindow();
}

// Canvas pixels top-down, resized to the output size. Caller unloads.
// With `alpha`, the canvas holds premultiplied colour over a transparent background: it is
// resized premultiplied (so edges do not pick up dark fringes), then made straight. Without
// it the frame is opaque, as in an mp4: a transparent background shows as black.
Image grabFrame(const Canvas& canvas,int W,int H,bool alpha=false){
    Image image=LoadImageFromTexture(canvas.output().texture);
    if (!image.data) return image;
    ImageFlipVertical(&image);
    if (image.width!=W || image.height!=H) ImageResize(&image,W,H);
    unsigned char* px=(unsigned char*)image.data;
    const size_t count=(size_t)image.width*image.height;
    if (alpha) unpremultiply(px,count);
    else for (size_t i=0;i<count;i++) px[i*4+3]=255;
    return image;
}

bool saveFrame(const Canvas& canvas,int W,int H,const std::string& path,bool alpha=false){
    Image image=grabFrame(canvas,W,H,alpha);
    if (!image.data) return false;
    bool ok=ExportImage(image,path.c_str());
    UnloadImage(image);
    if (!ok) fprintf(stderr,"cannot write frame: %s\n",path.c_str());
    return ok;
}

std::string quote(const std::string& s) { return "\"" + s + "\""; }

// Output containers. mp4 is H.264 (or --encoder); prores is ProRes 4444 in .mov, the
// editing format Premiere, Resolve and Final Cut take with alpha; webm is VP9, with alpha
// for browsers and OBS.
enum class Format { Mp4, ProRes, WebM };
const char* extension(Format f) { return f == Format::ProRes ? ".mov" : f == Format::WebM ? ".webm" : ".mp4"; }

std::string formatArgs(Format f, bool alpha, int crf) {
    if (f == Format::ProRes)
        return std::string(" -c:v prores_ks -profile:v 4444 -vendor apl0 -pix_fmt ") +
               (alpha ? "yuva444p10le -alpha_bits 16" : "yuv444p10le");
    // VP9 alpha needs auto-alt-ref off; the crf scale is 0..63, so ours is scaled up a little.
    return " -c:v libvpx-vp9 -crf " + std::to_string(std::min(63, crf + 12)) + " -b:v 0 -row-mt 1 -deadline good -cpu-used 4" +
           (alpha ? " -pix_fmt yuva420p -auto-alt-ref 0" : " -pix_fmt yuv420p");
}

// The colour description written into every encoded video (and declared on GPU YUV input).
const char* const COLOR_TAGS = " -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv";

std::string audioArgs(Format f) {
    return f == Format::ProRes ? " -c:a pcm_s16le" : f == Format::WebM ? " -c:a libopus -b:a 160k" : " -c:a aac -b:a 192k";
}

bool endsWith(const std::string& s, const char* tail) {
    const size_t n = strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

// ffmpeg video codec arguments. Each hardware family spells constant quality and speed its
// own way, so --crf and --preset are translated: the scales are close, not identical.
std::string videoCodecArgs(const std::string& encoder, const char* preset, int crf) {
    const std::string q = std::to_string(crf);
    std::string a = " -c:v " + encoder;
    if (endsWith(encoder, "_nvenc"))
        a += " -rc vbr -cq " + q + " -b:v 0 -pix_fmt yuv420p";
    else if (endsWith(encoder, "_qsv"))
        a += " -global_quality " + q + " -pix_fmt nv12";
    else if (endsWith(encoder, "_amf"))
        a += " -rc cqp -qp_i " + q + " -qp_p " + q + " -qp_b " + q + " -pix_fmt yuv420p";
    else
        a += " -crf " + q + " -pix_fmt yuv420p";
    if (preset) a += (endsWith(encoder, "_amf") ? " -quality " : " -preset ") + std::string(preset);
    return a;
}

// cmd.exe strips the first and last quote of a command line that holds several quoted
// tokens, so on Windows the whole line gets one more enclosing pair.
std::string shellLine(const std::string& cmd) {
#ifdef _WIN32
    return "\"" + cmd + "\"";
#else
    return cmd;
#endif
}

// One argument of a child command line, quoted for the shell popen runs (props are JSON,
// full of quotes).
std::string shellArg(const std::string& s) {
#ifdef _WIN32
    std::string q = "\"";
    size_t slashes = 0;
    for (char ch : s) {
        if (ch == '\\') { slashes++; q += ch; continue; }
        if (ch == '"') q.append(slashes + 1, '\\');
        slashes = 0;
        q += ch;
    }
    q.append(slashes, '\\');
    return q + "\"";
#else
    std::string q = "'";
    for (char ch : s) q += ch == '\'' ? std::string("'\\''") : std::string(1, ch);
    return q + "'";
#endif
}

// --jobs: the frames are split into contiguous ranges, each drawn and encoded by a child
// process (`--range A:B --chunk PATH`). Frames carry no state, so a range renders exactly
// as it would inside one long render. Returns false if any child failed.
bool renderChunks(const std::string& exe, const std::vector<std::string>& args, int duration, int jobs,
                  const std::vector<std::string>& chunks) {
    struct Child { FILE* out = nullptr; int a = 0, b = 0; std::atomic<int> done{ 0 }; std::atomic<bool> ended{ false }; std::thread reader; };
    std::vector<Child> kids(jobs);
    for (int j = 0; j < jobs; j++) {
        Child& k = kids[j];
        k.a = (int)((long long)duration * j / jobs);
        k.b = (int)((long long)duration * (j + 1) / jobs);
        std::string cmd = shellArg(exe);
        for (const auto& a : args) cmd += " " + shellArg(a);
        cmd += " --no-music --range " + std::to_string(k.a) + ":" + std::to_string(k.b);
        if (!chunks.empty()) cmd += " --chunk " + shellArg(chunks[j]);
        if (getenv("RAYMOTION_DEBUG_CMD")) printf("[CMD] %s\n", cmd.c_str());
        k.out = popen(shellLine(cmd).c_str(), "r");
        if (!k.out) { fprintf(stderr, "cannot start render process %d\n", j); return false; }
    }
    // Children print "[frame/total]"; each reader turns that into frames done in its range.
    for (auto& k : kids)
        k.reader = std::thread([&k] {
            char line[256];
            while (fgets(line, sizeof line, k.out)) {
                int f = 0;
                if (sscanf(line, " [%d/", &f) == 1) k.done = std::max(k.done.load(), f - k.a + 1);
            }
            k.ended = true;
        });
    int shown = -1;
    for (;;) {
        bool running = false;
        int done = 0;
        for (auto& k : kids) {
            done += std::min(k.done.load(), k.b - k.a);
            running |= k.done.load() < k.b - k.a;
        }
        if (done / 30 != shown / 30 || !running) { printf("[%4d/%4d] %d jobs\n", done, duration, jobs); fflush(stdout); shown = done; }
        if (!running) break;
        // a child that died early never reports its last frame, but its output ends
        bool allEnded = true;
        for (auto& k : kids) allEnded &= k.ended.load();
        if (allEnded) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    bool ok = true;
    for (int j = 0; j < jobs; j++) {
        kids[j].reader.join();
        const int rc = pclose(kids[j].out);
        if (rc != 0) { fprintf(stderr, "render process %d (frames %d-%d) exited with %d\n", j, kids[j].a, kids[j].b - 1, rc); ok = false; }
    }
    return ok;
}

// --props value: inline JSON, or @path to a JSON file.
Json loadProps(const char* arg) {
    if (arg[0] != '@') return Json::parse(arg);
    std::ifstream in(std::filesystem::u8path(arg + 1), std::ios::binary);
    if (!in) throw std::runtime_error(std::string("cannot read props file: ") + (arg + 1));
    std::stringstream text;
    text << in.rdbuf();
    return Json::parse(text.str());
}

// Builds a composition from its default props merged with `overrides`, then checks it.
// `drawing` runs the composition's asset hook first; listing metadata skips it.
void prepare(Comp& c, const Json& overrides, bool drawing) {
    const Json props = c.defaultProps.merged(overrides.isNull() ? Json(Json::Object{}) : overrides);
    if (drawing && c.assets) c.assets(c, props);
    if (c.build) c.build(c, props);
    else if (overrides.size()) fprintf(stderr, "note: '%s' takes no props; --props ignored\n", c.name.c_str());
    if (c.w <= 0 || c.h <= 0 || c.fps <= 0 || c.duration <= 0)
        throw std::runtime_error("composition '" + c.name + "' needs positive size, fps and duration");
}

void usage() {
    puts("usage:");
    puts("  raymotion list                                  list compositions");
    puts("  raymotion preview <name> [--mute] [--at FRAME]  play with sound in a live window (esc quits);");
    puts("                        space pauses; drag the bar to seek; , and . step a frame");
    puts("                        (shift: a second); home and end; --at opens paused there;");
    puts("                        with --script, the window reloads when the script is saved");
    puts("                        (--no-reload turns that off)");
    puts("  raymotion render  <name> [--crf N] [--encoder NAME] [--preset NAME]");
    puts("                        [--draft] [--mute] [--png-frames]");
    puts("                        render every frame via raylib, pipe to ffmpeg -> mp4");
    puts("                        --png-frames writes a PNG sequence instead (no ffmpeg)");
    puts("                        --frames-dir DIR  where --png-frames (and the working");
    puts("                          files of a render) go; default out/<name>_frames");
    puts("                        --encoder NAME any ffmpeg encoder (default h264 = libx264;");
    puts("                          h264_nvenc, hevc_nvenc, h264_qsv, h264_amf are hardware)");
    puts("                        --preset NAME encoder speed: ultrafast..veryslow for x264,");
    puts("                          p1..p7 for nvenc, speed|balanced|quality for amf");
    puts("                        --crf N  quality, lower is better (default 19)");
    puts("                        --format F mp4 (default), prores (ProRes 4444 .mov) or");
    puts("                          webm (VP9)");
    puts("                        --alpha  transparent background (prores, webm or");
    puts("                          --png-frames; prores is the default with --alpha)");
    puts("                        --jobs N render N chunks of frames in parallel processes,");
    puts("                          then join them without re-encoding");
    puts("                        --cpu-yuv send RGBA frames and let ffmpeg convert them; by");
    puts("                          default 4:2:0 output is converted to YUV on the GPU");
    puts("  raymotion still   <name> --at FRAME [--png PATH] write one PNG frame");
    puts("                        --alpha  transparent background (an RGBA PNG)");
    puts("  raymotion props   <name>                        print the default props (JSON)");
    puts("  raymotion audiocheck <name>                     loudness, peak and faults in voice");
    puts("                        lines, silences and captions; exit 1 when there are any");
    puts("  raymotion prefabs                               list prefabs and their default props");
    puts("options: --ffmpeg PATH overrides auto-detected ffmpeg binary");
    puts("         --ss N        supersampling 1, 2 or 4 (default: the composition's)");
    puts("         --props JSON  input props merged over the defaults; @file.json reads a file");
    puts("         --script PATH load a runtime composition (.as); repeat for multiple files,");
    puts("                       or compile and run one native C++ composition (.cpp/.cc/.cxx)");
    puts("         --cpp-entry FUNCTION registration function name (default registerComps)");
}

int runMain(int argc, const char** argv, const RegisterFn& registerAll) {
    const char* mode = argc > 1 ? argv[1] : "";
    if (!strcmp(mode, "list")) {
        Registry comps; registerAll(comps);
        for (auto& c : comps) {
            prepare(c, Json(), false);
            printf("%-22s %dx%d @%dfps  %.1fs  audio=%d\n", c.name.c_str(), c.w, c.h, c.fps,
                   (double)c.duration / c.fps, (int)media::hasAudio(c));
        }
        return 0;
    }
    if (!strcmp(mode, "prefabs")) {
        Registry comps; registerAll(comps);   // registration also fills the prefab registry
        for (const auto& n : prefab::names())
            printf("%-22s %s\n", n.c_str(), prefab::get(n).defaultProps.dump().c_str());
        return 0;
    }
    if (!strcmp(mode, "help") || !mode[0]) { usage(); return 1; }

    if (argc < 3) { usage(); return 1; }
    const std::string want = argv[2];

    const char* crfArg = nullptr, *ffArg = nullptr, *atArg = nullptr, *pngArg = nullptr, *ssArg = nullptr, *propsArg = nullptr,
               *encoderArg = nullptr, *presetArg = nullptr, *formatArg = nullptr, *rangeArg = nullptr, *chunkArg = nullptr,
               *framesDirArg = nullptr;
    bool draft = false, noMusic = false, pngFrames = false, alpha = false, noReload = false, cpuYuv = false;
    int jobs = 1;
    std::vector<std::string> childArgs = { "render", argv[2] };   // what a --jobs child is given
    std::vector<std::string> watched;                             // files a preview reloads on: scripts, a props file
    for (int i = 3; i < argc; i++) {
        const int from = i;
        if (!strcmp(argv[i], "--crf") && i+1 < argc) crfArg = argv[++i];
        else if (!strcmp(argv[i], "--ffmpeg") && i+1 < argc) ffArg = argv[++i];
        else if (!strcmp(argv[i], "--encoder") && i+1 < argc) encoderArg = argv[++i];
        else if (!strcmp(argv[i], "--preset") && i+1 < argc) presetArg = argv[++i];
        else if (!strcmp(argv[i], "--at") && i+1 < argc) atArg = argv[++i];
        else if (!strcmp(argv[i], "--png") && i+1 < argc) pngArg = argv[++i];
        else if (!strcmp(argv[i], "--ss") && i+1 < argc) ssArg = argv[++i];
        else if (!strcmp(argv[i], "--props") && i+1 < argc) propsArg = argv[++i];
        else if (!strcmp(argv[i], "--script") && i+1 < argc) watched.emplace_back(argv[++i]); // loaded by runCli; forward to workers
        else if (!strcmp(argv[i], "--draft")) draft = true;
        else if (!strcmp(argv[i], "--mute") || !strcmp(argv[i], "--no-music")) noMusic = true;
        else if (!strcmp(argv[i], "--png-frames")) pngFrames = true;
        else if (!strcmp(argv[i], "--format") && i+1 < argc) formatArg = argv[++i];
        else if (!strcmp(argv[i], "--alpha")) alpha = true;
        else if (!strcmp(argv[i], "--cpu-yuv")) cpuYuv = true;
        else if (!strcmp(argv[i], "--frames-dir") && i+1 < argc) framesDirArg = argv[++i];
        else if (!strcmp(argv[i], "--jobs") && i+1 < argc) { jobs = atoi(argv[++i]); continue; }
        else if (!strcmp(argv[i], "--no-reload")) { noReload = true; continue; }
        else if (!strcmp(argv[i], "--range") && i+1 < argc) { rangeArg = argv[++i]; continue; }   // internal: a --jobs child
        else if (!strcmp(argv[i], "--chunk") && i+1 < argc) { chunkArg = argv[++i]; continue; }
        else continue;
        for (int k = from; k <= i; k++) childArgs.push_back(argv[k]);
    }
    if (jobs < 1) { puts("--jobs needs a positive count"); return 1; }
    Format format = alpha ? Format::ProRes : Format::Mp4;
    if (formatArg) {
        if (!strcmp(formatArg, "mp4")) format = Format::Mp4;
        else if (!strcmp(formatArg, "prores") || !strcmp(formatArg, "mov")) format = Format::ProRes;
        else if (!strcmp(formatArg, "webm")) format = Format::WebM;
        else { printf("unknown --format '%s' (mp4, prores or webm)\n", formatArg); return 1; }
    }
    if (alpha && format == Format::Mp4 && !pngFrames) {
        puts("mp4 (H.264) has no alpha channel: use --format prores or --format webm with --alpha");
        return 1;
    }
    if (encoderArg && format != Format::Mp4) { puts("--encoder applies to mp4 only"); return 1; }

    Registry comps; registerAll(comps);
    Comp* comp = nullptr;
    for (auto& c : comps) if (c.name == want) comp = &c;
    if (!comp) { printf("unknown composition '%s'\n", want.c_str()); usage(); return 1; }
    if (!strcmp(mode, "props")) { puts(comp->defaultProps.dump().c_str()); return 0; }
    if (ffArg) media::setFfmpeg(ffArg);   // before the asset hook, which may encode with it
    prepare(*comp, propsArg ? loadProps(propsArg) : Json(), true);
    // ---- audiocheck: faults in the sound and the captions, without drawing ---
    if (!strcmp(mode, "audiocheck")) {
        const media::AudioReport r = media::checkAudio(*comp);
        if (std::isfinite(r.loudness)) printf("loudness %.1f LUFS, true peak %.1f dBTP\n", r.loudness, r.truePeak);
        else puts("no sound");
        for (const media::AudioIssue& i : r.issues) printf("%7.2fs  %s\n", i.time, i.what.c_str());
        printf("%d issue%s\n", (int)r.issues.size(), r.issues.size() == 1 ? "" : "s");
        return r.issues.empty() ? 0 : 1;
    }
    if (alpha) {
        comp->background = BLANK;
        if (comp->render) fprintf(stderr, "note: '%s' draws with a custom renderer; its background may not be transparent\n", comp->name.c_str());
    }

    int W = comp->w, H = comp->h;
    if (draft) { W = (W / 2) & ~1; H = (H / 2) & ~1; }   // yuv420p needs even dimensions

    // ---- still: one deterministic frame --------------------------------------
    if (!strcmp(mode, "still")) {
        int at = atArg ? atoi(atArg) : 0;
        if (at < 0 || at >= comp->duration) { printf("frame out of range [0,%d)\n", comp->duration); return 1; }
        std::string path;
        if (pngArg) path = pngArg;
        else { char b[96]; snprintf(b, sizeof b, "out/%s_still_%04d.png", comp->name.c_str(), at); path = b; }
        std::error_code ec;
        auto parent=std::filesystem::path(path).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent,ec);
        if (ec){ fprintf(stderr,"cannot create PNG directory: %s\n",ec.message().c_str()); return 2; }
        SetConfigFlags(FLAG_WINDOW_HIDDEN);   // an offscreen job: no window to take the foreground from whoever is working
        InitWindow(W, H, "raymotion-still");
        Canvas canvas;
        if (!canvas.load(comp->w,comp->h,canvasScale(*comp,ssArg,draft))){ CloseWindow(); return 2; }
        // Frames carry no state between them, so only the requested one is drawn.
        BeginDrawing();
        drawFrame(*comp, at, canvas);
        EndDrawing();              // capture the offscreen canvas, independent of desktop size
        bool ok = saveFrame(canvas,W,H,path,alpha);
        closeCanvas(canvas);
        if (!ok) return 2;
        printf("wrote %s\n", path.c_str());
        return 0;
    }

    // ---- preview: interactive playback ----------------------------------------
    if (!strcmp(mode, "preview")) {
        SetConfigFlags(FLAG_WINDOW_RESIZABLE);
        InitWindow(W, H, ("raymotion preview - " + comp->name).c_str());
        // The desktop may clamp height independently; re-fit both dimensions.
        Rectangle initialFit=fitCanvas(comp->w,comp->h,GetScreenWidth(),GetScreenHeight());
        SetWindowSize((int)initialFit.width,(int)initialFit.height);
        SetWindowMinSize(240,240);
        Canvas canvas;
        if (!canvas.load(comp->w,comp->h,canvasScale(*comp,ssArg,draft))){ CloseWindow(); return 2; }
        SetTargetFPS(60);
        PreviewAudio audio;
        if (!noMusic && media::hasAudio(*comp) && !audio.start(media::mixAudio(*comp, AUDIO_RATE)))
            fprintf(stderr, "no audio device: previewing without sound\n");
        double playhead = 0, speed = 1.0;
        bool paused = false;
        // The seek bar: drag it, or step with , and . (shift: one second), Home and End.
        // It shows while paused, while dragging and for two seconds after the pointer moves.
        Scrubber bar;
        bool dragging = false, barShown = false;
        double pointerMovedAt = -10;
        if (atArg) {                                         // --at FRAME: open paused on that frame
            playhead = std::clamp(atoi(atArg), 0, comp->duration - 1);
            paused = true;
        }
        // Live reload: when a script (or a --props @file) is saved, the composition is
        // loaded again in this window and the playhead stays where it is. A script that
        // does not compile, or throws while drawing, is reported in the window and on
        // stderr; the last good version keeps playing until the next save.
        if (propsArg && propsArg[0] == '@') watched.emplace_back(propsArg + 1);
        if (noReload) watched.clear();
        auto stamps = [&watched] {
            std::vector<std::filesystem::file_time_type> out;
            for (const std::string& file : watched) {
                std::error_code ec;
                out.push_back(std::filesystem::last_write_time(std::filesystem::u8path(file), ec));
                if (ec) out.back() = {};                    // being replaced by the editor: looks changed, then settles
            }
            return out;
        };
        std::vector<std::filesystem::file_time_type> loaded = stamps(), seen = loaded;
        double nextPoll = 0, reloadedAt = -10;
        std::string problem;                                 // shown until a reload succeeds, or (a drawing error) a frame draws
        bool loadFailed = false;                             // `problem` is from a reload: drawing the old version does not clear it
        int canvasFactor = canvasScale(*comp, ssArg, draft);
        const char* testSeconds = getenv("RAYMOTION_PREVIEW_SECONDS");   // tests: quit after this long
        std::string testShot = getenv("RAYMOTION_PREVIEW_SHOT") ? getenv("RAYMOTION_PREVIEW_SHOT") : "";
        std::string printed;                                 // the last message on stderr: a frame that keeps failing says so once
        auto report = [&problem, &printed](const std::string& what) {
            problem = what;
            if (what == printed) return;
            printed = what;
            fprintf(stderr, "raymotion: %s\n", what.c_str());
            fflush(stderr);
        };
        auto reload = [&] {
            try {
                Registry fresh;
                registerAll(fresh);
                Comp* found = nullptr;
                for (auto& c : fresh) if (c.name == want) found = &c;
                if (!found) throw std::runtime_error("composition '" + want + "' is no longer registered (was c.name changed?)");
                prepare(*found, propsArg ? loadProps(propsArg) : Json(), true);
                if (alpha) found->background = BLANK;
                const int factor = canvasScale(*found, ssArg, draft);
                const bool resized = found->w != comp->w || found->h != comp->h;
                const double seconds = std::fmod(playhead, (double)comp->duration) / comp->fps;
                audio.stop();
                if (resized || factor != canvasFactor) {
                    canvas.unload();
                    if (!canvas.load(found->w, found->h, factor)) throw std::runtime_error("cannot allocate the canvas for the new size");
                    canvasFactor = factor;
                }
                const size_t index = (size_t)(found - fresh.data());
                comps = std::move(fresh);                    // frees the previous program after the new one is ready
                comp = &comps[index];
                if (resized) {
                    const Rectangle fit = fitCanvas(comp->w, comp->h, GetScreenWidth(), GetScreenHeight());
                    SetWindowSize(std::max(240, (int)fit.width), std::max(240, (int)fit.height));
                }
                playhead = std::fmod(seconds * comp->fps, (double)comp->duration);
                if (!noMusic && media::hasAudio(*comp) && audio.start(media::mixAudio(*comp, AUDIO_RATE))) audio.seek(playhead / comp->fps);
                problem.clear();
                printed.clear();
                loadFailed = false;
                reloadedAt = GetTime();
                printf("reloaded %s (%dx%d, %d frames)\n", comp->name.c_str(), comp->w, comp->h, comp->duration);
                fflush(stdout);
            } catch (const std::exception& e) {
                loadFailed = true;
                report(e.what());
            }
        };
        while (!WindowShouldClose()) {   // esc (raylib's exit key) or the window's close button
            if (testSeconds && GetTime() > atof(testSeconds)) break;
            if (!watched.empty() && GetTime() >= nextPoll) {
                nextPoll = GetTime() + 0.25;
                // Reload once the file has stopped changing: two polls with the same time.
                const auto now = stamps();
                if (now != loaded && now == seen) { loaded = now; reload(); }
                seen = now;
            }
            const int frame = (int)playhead % comp->duration;
            BeginDrawing();
            try {
                presentFrame(*comp, frame, canvas);
                if (!loadFailed) problem.clear();            // it draws: an earlier drawing error is over
            } catch (const std::exception& e) {
                recoverFromDrawError();
                if (!loadFailed) report(e.what());
            }
            ClearBackground(BLACK);
            DrawTexturePro(canvas.output().texture, { 0, 0, (float)comp->w, -(float)comp->h },
                           fitCanvas(comp->w, comp->h, GetScreenWidth(), GetScreenHeight()), { 0, 0 }, 0, WHITE);
            char hud[128]; snprintf(hud, sizeof hud, "[%04d/%04d] x%.2f [%s]%s",
                frame, comp->duration, speed, paused ? "PAUSED" : "PLAY", GetTime() - reloadedAt < 1.5 ? "  RELOADED" : "");
            DrawText(hud, 12, 12, 18, Color{ (unsigned char)240, (unsigned char)240, (unsigned char)255, (unsigned char)180 });
            int bandH = 0;
            if (!problem.empty()) {
                // The message on a band along the bottom, wrapped to the window, four lines at most.
                const int size = 16, perLine = std::max(20, (GetScreenWidth() - 24) / 9);
                std::vector<std::string> lines;
                for (size_t at = 0; at < problem.size() && lines.size() < 4; ) {
                    size_t end = std::min(problem.size(), at + (size_t)perLine);
                    const size_t nl = problem.find('\n', at);
                    if (nl != std::string::npos && nl < end) end = nl;
                    lines.push_back(problem.substr(at, end - at));
                    at = end + (end < problem.size() && problem[end] == '\n' ? 1 : 0);
                }
                bandH = (int)lines.size() * (size + 4) + 16;
                const int top = GetScreenHeight() - bandH;
                DrawRectangle(0, top, GetScreenWidth(), bandH, Color{ (unsigned char)120, (unsigned char)24, (unsigned char)24, (unsigned char)230 });
                for (size_t i = 0; i < lines.size(); i++)
                    DrawText(lines[i].c_str(), 12, top + 8 + (int)i * (size + 4), size, Color{ (unsigned char)255, (unsigned char)236, (unsigned char)230, (unsigned char)255 });
            }
            bar = scrubber(GetScreenWidth(), GetScreenHeight(), bandH);
            const Vector2 pointer = GetMousePosition(), moved = GetMouseDelta();
            if (moved.x != 0 || moved.y != 0) pointerMovedAt = GetTime();
            barShown = paused || dragging || GetTime() - pointerMovedAt < 2.0;
            if (barShown) {
                const Color ink{ (unsigned char)240, (unsigned char)240, (unsigned char)255, (unsigned char)235 };
                DrawRectangleRec(bar.strip, Color{ (unsigned char)0, (unsigned char)0, (unsigned char)0, (unsigned char)160 });
                const std::string when = timecode(frame, comp->fps) + " / " + timecode(comp->duration, comp->fps);
                DrawText(when.c_str(), (int)bar.track.x, (int)bar.strip.y + 7, 16, ink);
                DrawRectangleRec(bar.track, Color{ (unsigned char)255, (unsigned char)255, (unsigned char)255, (unsigned char)60 });
                const float x = scrubX(bar.track, frame, comp->duration);
                DrawRectangleRec({ bar.track.x, bar.track.y, x - bar.track.x, bar.track.height }, ink);
                for (const auto& root : comp->roots)         // where each top-level scene starts
                    if (root->start > 0 && root->start < comp->duration)
                        DrawRectangleRec({ scrubX(bar.track, root->start, comp->duration) - 1, bar.track.y - 4, 2, bar.track.height + 8 },
                                         Color{ (unsigned char)255, (unsigned char)255, (unsigned char)255, (unsigned char)150 });
                DrawCircleV({ x, bar.track.y + bar.track.height / 2 }, dragging ? 9.f : 7.f, ink);
            }
            if (testSeconds && !testShot.empty() && GetTime() > atof(testSeconds) - 0.4) {   // tests: what the window showed
                rlDrawRenderBatchActive();
                Image shot = LoadImageFromScreen();
                ExportImage(shot, testShot.c_str());
                UnloadImage(shot);
                testShot.clear();
            }
            EndDrawing();
            if (IsKeyDown(KEY_RIGHT)) speed = 2.0; else if (IsKeyDown(KEY_LEFT)) speed = 0.25; else speed = 1.0;
            int kp = GetKeyPressed();
            if (kp == KEY_SPACE) paused = !paused;   // rare spurious repeats; acceptable for a preview
            auto seekTo = [&](int to) {
                playhead = std::clamp(to, 0, comp->duration - 1);
                if (audio.active()) audio.seek(playhead / comp->fps);
            };
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && barShown && CheckCollisionPointRec(pointer, bar.strip)) dragging = true;
            if (dragging && !IsMouseButtonDown(MOUSE_BUTTON_LEFT)) dragging = false;
            if (dragging) seekTo(scrubFrame(bar.track, pointer.x, comp->duration));
            auto pressed = [](int key) { return IsKeyPressed(key) || IsKeyPressedRepeat(key); };
            const int stride = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT) ? comp->fps : 1;
            if (pressed(KEY_PERIOD)) { paused = true; seekTo(frame + stride); }
            if (pressed(KEY_COMMA)) { paused = true; seekTo(frame - stride); }
            if (IsKeyPressed(KEY_HOME)) seekTo(0);
            if (IsKeyPressed(KEY_END)) { paused = true; seekTo(comp->duration - 1); }
            // Sound plays at normal speed only; then the audio clock drives the playhead.
            bool audible = audio.active() && !paused && !dragging && speed == 1.0;
            if (audible) {
                if (!audio.playing()) audio.seek(std::fmod(playhead, (double)comp->duration) / comp->fps);
                audio.play(true);
                playhead = audio.seconds() * comp->fps;
            } else {
                audio.play(false);
                if (!paused && !dragging) playhead += comp->fps * GetFrameTime() * speed;
            }
        }
        audio.stop();
        closeCanvas(canvas);
        return 0;
    }

    // ---- render: frames streamed into ffmpeg while the next ones draw ---------
    if (!strcmp(mode, "render")) {
        // A --jobs child draws frames [first, last) only, into its own chunk file.
        int first = 0, last = comp->duration;
        if (rangeArg && (sscanf(rangeArg, "%d:%d", &first, &last) != 2 || first < 0 || last > comp->duration || first >= last)) {
            printf("bad --range '%s'\n", rangeArg); return 1;
        }
        const bool child = rangeArg != nullptr;
        jobs = std::max(1, std::min(jobs, comp->duration / 15));   // a chunk of at least half a second or so
        std::string dir = framesDirArg ? std::string(framesDirArg) : "out/" + comp->name + (draft ? "_draft_frames" : "_frames");
        std::filesystem::create_directories(dir);
        // Remove only generated numbered frames, never unrelated directory contents.
        if (!child) for (const auto& entry : std::filesystem::directory_iterator(dir)){
            const std::string name=entry.path().filename().string();
            if (name.size()>=10 && name.front()=='f' && name.substr(name.size()-4)==".png" &&
                std::all_of(name.begin()+1,name.end()-4,[](char ch){ return ch>='0' && ch<='9'; }) &&
                entry.is_regular_file()) std::filesystem::remove(entry.path());
        }
        std::string ff;
        if (!pngFrames) {
            ff = media::ffmpeg();
            if (ff.empty()) { puts("ffmpeg not found (use --ffmpeg PATH, or --png-frames to skip encoding)"); return 2; }
        }
        std::string wav = "", mp4 = chunkArg ? chunkArg : "out/" + comp->name + (draft ? "_draft" : "") + extension(format);
        // The captions as a sidecar file beside the finished video.
        auto sidecar = [&] {
            if (!comp->subtitles || chunkArg) return;
            const std::string srt = std::filesystem::path(mp4).replace_extension(".srt").string();
            if (!sub::writeSrt(srt, *comp->subtitles)) fprintf(stderr, "cannot write %s\n", srt.c_str());
        };
        if (!noMusic && !pngFrames && media::hasAudio(*comp)) {
            wav = dir + "/track.wav";
            if (!media::writeWav(wav, media::mixAudio(*comp, AUDIO_RATE), AUDIO_RATE)) { puts("wav write failed"); wav.clear(); }
        }

        if (jobs > 1 && !child) {
            // Chunks are encoded with the final codec, so joining them is a stream copy;
            // the soundtrack is muxed once, over the whole picture.
            const auto t0 = std::chrono::steady_clock::now();
            std::vector<std::string> chunks;
            for (int j = 0; j < jobs && !pngFrames; j++)
                chunks.push_back(dir + "/chunk" + std::to_string(j) + extension(format));
            auto cleanup = [&] { std::error_code ec; for (const auto& c : chunks) std::filesystem::remove(c, ec); };
            if (!renderChunks(std::filesystem::absolute(argv[0]).make_preferred().string(), childArgs, comp->duration, jobs, chunks)) { cleanup(); fprintf(stderr, "render failed\n"); return 3; }
            if (pngFrames) {
                printf("rendered %d frames in %.1fs with %d jobs -> %s/\n", comp->duration, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), jobs, dir.c_str());
                return 0;
            }
            const std::string list = dir + "/chunks.txt";
            {
                std::ofstream out(std::filesystem::u8path(list), std::ios::binary);
                for (const auto& c : chunks) out << "file '" << std::filesystem::path(c).filename().string() << "'\n";
            }
            std::string cmd = quote(ff) + " -y -hide_banner -loglevel warning -f concat -safe 0 -i " + quote(list);
            if (!wav.empty()) cmd += " -i " + quote(wav) + " -map 0:v -map 1:a";
            cmd += " -c:v copy";
            if (!wav.empty()) cmd += audioArgs(format) + " -shortest";
            if (format == Format::Mp4) cmd += " -movflags +faststart";
            cmd += " " + quote(mp4);
            if (getenv("RAYMOTION_DEBUG_CMD")) printf("[CMD] %s\n", cmd.c_str());
            const int rc = system(shellLine(cmd).c_str());
            cleanup();
            std::error_code ec;
            std::filesystem::remove(list, ec);
            if (rc != 0) { fprintf(stderr, "render failed: joining the chunks, ffmpeg exited with %d\n", rc); return 3; }
            sidecar();
            printf("rendered %d frames in %.1fs with %d jobs -> %s\n", comp->duration, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), jobs, mp4.c_str());
            return 0;
        }

        SetConfigFlags(FLAG_WINDOW_HIDDEN);   // a render draws offscreen: a visible window only steals the foreground (and one per --jobs chunk)
        InitWindow(W, H, ("raymotion render - " + comp->name).c_str());
        Canvas canvas;
        if (!canvas.load(comp->w,comp->h,canvasScale(*comp,ssArg,draft))){ CloseWindow(); return 2; }
        // Drafts are downscaled on the GPU: an exact 2:1 bilinear draw is a 2x2 box filter.
        RenderTexture scaled{};
        const bool resize = W != comp->w || H != comp->h;
        FrameStream stream;
        // An 8-bit 4:2:0 encoder gets its frames as yuv420p, converted on the GPU: less than
        // half the bytes to read back and pipe, and no conversion in the encoder process,
        // which matters most when --jobs runs several of them. Alpha and ProRes 4444 keep
        // RGBA, as does a GPU that cannot build the conversion pass.
        bool yuv = !pngFrames && !cpuYuv && !alpha && format != Format::ProRes && W % 2 == 0 && H % 2 == 0;
        FILE* pipe = nullptr;
        if (!pngFrames) {
            if (resize) {
                scaled = LoadRenderTexture(W, H);
                SetTextureFilter(canvas.output().texture, TEXTURE_FILTER_BILINEAR);
            }
            // The sink runs on the writer thread, so making alpha straight costs no drawing
            // time. It is given the pipe below, once the frame format is known and before
            // any frame is pushed.
            auto out = std::make_shared<FILE*>(nullptr);
            std::vector<unsigned char> straight;
            auto sink = [out, alpha, straight](const unsigned char* pixels, size_t bytes) mutable {
                if (!alpha) return fwrite(pixels, 1, bytes, *out) == bytes;
                straight.assign(pixels, pixels + bytes);
                unpremultiply(straight.data(), bytes / 4);
                return fwrite(straight.data(), 1, bytes, *out) == bytes;
            };
            if (yuv && !stream.open(W, H, sink, 3, FrameStream::Pixels::Yuv420)) {
                fprintf(stderr, "note: GPU YUV conversion is not available here; sending RGBA frames\n");
                yuv = false;
            }
            if (!yuv && !stream.open(W, H, sink)) { fprintf(stderr, "cannot start frame readback\n"); closeCanvas(canvas); return 3; }
            int crf = crfArg ? atoi(crfArg) : 19;
            // Every output is BT.709 (the HD standard; sRGB shares its primaries) in limited
            // range, and says so in its tags, so players do not guess BT.601 from an untagged
            // stream. GPU YUV frames already are that; RGBA frames are converted to it here.
            std::string cmd = quote(ff) + " -y -hide_banner -loglevel warning"
                " -f rawvideo -pix_fmt " + (yuv ? "yuv420p" : "rgba") + " -s " + std::to_string(W) + "x" + std::to_string(H) +
                " -framerate " + std::to_string(comp->fps) + (yuv ? std::string(COLOR_TAGS) : std::string()) + " -i -";
            if (!wav.empty()) cmd += " -i " + quote(wav);
            cmd += " -frames:v " + std::to_string(last - first);
            // RGBA frames arrive bottom-up, straight from GL. The frames that leave a filter
            // carry their own colour properties, which win over the output options, so they
            // are set here too.
            if (!yuv) cmd += " -vf vflip,scale=out_color_matrix=bt709:out_range=tv,"
                             "setparams=colorspace=bt709:color_primaries=bt709:color_trc=bt709:range=tv";
            if (format == Format::Mp4) {
                cmd += videoCodecArgs(encoderArg ? encoderArg : "h264", presetArg, crf) + " -movflags +faststart";
            } else cmd += formatArgs(format, alpha, crf);
            cmd += COLOR_TAGS;
            if (!wav.empty()) cmd += audioArgs(format) + " -shortest";
            cmd += " " + quote(mp4);
            if (getenv("RAYMOTION_DEBUG_CMD")) printf("[CMD] %s\n", cmd.c_str());
#ifdef _WIN32
            pipe = popen(shellLine(cmd).c_str(), "wb");   // binary: no CRLF translation of pixels
#else
            pipe = popen(shellLine(cmd).c_str(), "w");    // POSIX pipes are always binary
#endif
            if (!pipe) { fprintf(stderr, "cannot start ffmpeg: %s\n", ff.c_str()); stream.close(); closeCanvas(canvas); return 3; }
            *out = pipe;
        }
        double t0 = GetTime();
        bool ok = true;
        for (int f = first; f < last && ok; f++) {
            BeginDrawing();
            drawFrame(*comp, f,canvas);
            EndDrawing();                 // flush before reading the canvas
            if (pngFrames) {
                char fname[160]; snprintf(fname, sizeof fname, "%s/f%05d.png", dir.c_str(), f);
                ok = saveFrame(canvas,W,H,fname,alpha);
            } else {
                if (resize) {
                    BeginTextureMode(scaled);
                    ClearBackground(BLANK);
                    // a copy, not a blend: transparent pixels must stay transparent
                    rlSetBlendFactors(RL_ONE, RL_ZERO, RL_FUNC_ADD);
                    BeginBlendMode(BLEND_CUSTOM);
                    DrawTexturePro(canvas.output().texture, { 0, 0, (float)comp->w, -(float)comp->h },
                                   { 0, 0, (float)W, (float)H }, { 0, 0 }, 0, WHITE);
                    EndBlendMode();
                    EndTextureMode();
                }
                ok = stream.push(resize ? scaled : canvas.output());
                if (!ok) fprintf(stderr, "ffmpeg stopped accepting frames at %d\n", f);
            }
            if (f % 15 == 0 || f+1 == last) {
                printf("[%4d/%4d]\n", f, comp->duration);
                fflush(stdout);   // a reader on the pipe (a --jobs parent, the render server) needs each line now
            }
        }
        if (pipe && !stream.close() && ok) { fprintf(stderr, "ffmpeg stopped accepting frames\n"); ok = false; }
        double dt = GetTime() - t0;
        if (scaled.id) UnloadRenderTexture(scaled);
        closeCanvas(canvas);
        if (pngFrames) {
            if (!ok) return 2;
            printf("rendered %d frames in %.1fs -> %s/\n", last - first, dt, dir.c_str());
            return 0;
        }
        int rc = pclose(pipe);
        if (!ok || rc != 0) { fprintf(stderr, "render failed: ffmpeg exited with %d (see its messages above)\n", rc); return 3; }
        sidecar();
        printf("rendered %d frames in %.1fs -> %s\n", last - first, dt, mp4.c_str());
        return 0;
    }

    usage();
    return 1;
}

} // namespace

int runCli(int argc, const char** argv, const RegisterFn& registerAll){
    // raylib's INFO lines drown the CLI's own output; RAYMOTION_VERBOSE=1 restores them.
    if (!getenv("RAYMOTION_VERBOSE")) SetTraceLogLevel(LOG_WARNING);
#ifndef _WIN32
    // If ffmpeg quits early (a bad encoder, a full disk), writing to its pipe must fail and
    // be reported, as on Windows, rather than kill the process with SIGPIPE.
    std::signal(SIGPIPE, SIG_IGN);
#endif
    icons::registerPrefabs();   // built-in prefabs first, so a project's own may replace them
    flags::registerPrefabs();
    geo::registerPrefabs();
    rig::registerPrefabs();
    flora::registerPrefabs();
    wx::registerPrefabs();
    try {
        // A .cpp script runs in its own compiled executable, which handles any .as scripts.
        if (auto status = runNativeCpp(argc, argv)) return *status;
        std::vector<std::string> scripts;
        std::vector<const char*> args;
        for (int i = 0; i < argc; ++i) {
            if (!strcmp(argv[i], "--script")) {
                if (i + 1 >= argc || !strncmp(argv[i + 1], "--", 2))
                    throw std::runtime_error("--script requires a file path");
                scripts.emplace_back(argv[++i]);
            } else args.push_back(argv[i]);
        }
        // Retain script arguments for --jobs worker processes after option normalization.
        for (const auto& path : scripts) { args.push_back("--script"); args.push_back(path.c_str()); }
        const int count = (int)args.size();
        args.push_back(nullptr);
        return runMain(count, args.data(), [registerAll, scripts](Registry& registry) {
            registerAll(registry);
            for (const auto& path : scripts) script::registerFile(registry, path);
        });
    }
    catch (const std::exception& error){
        fprintf(stderr,"raymotion: %s\n",error.what());
        return 2;
    }
}

} // namespace rmtn
