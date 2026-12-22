// jobs.cpp -- the job queue: uploads on disk, renders as child processes, progress from their output.
#include "jobs.hpp"
#include "proc.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <random>
#include <sstream>

namespace fs = std::filesystem;
using rmtn::Json;

namespace srv {
namespace {

constexpr size_t kLogTailBytes = 8192;

// Everything a child process writes, behind a shared_ptr: runProcess lets its reader thread go
// on when a grandchild still holds the pipe (a stuck --jobs worker, say), and that thread must
// not write into a call that has already returned.
struct Capture {
    std::mutex mu;
    std::string text;
    void write(const char* data, size_t size) {
        std::lock_guard<std::mutex> lock(mu);
        text.append(data, size);
    }
    std::string take(size_t maxBytes) {
        std::lock_guard<std::mutex> lock(mu);
        if (text.size() > maxBytes) text.erase(0, text.size() - maxBytes);
        return text;
    }
};

// A render's log file and the line it has not finished. close() is final: a write that arrives
// after it is dropped rather than reaching into a job that has moved on, or a server that has
// shut down.
struct RenderOutput {
    std::mutex mu;
    bool open = true;
    std::ofstream file;
    std::string pending;

    explicit RenderOutput(const fs::path& logFile) : file(logFile, std::ios::binary | std::ios::app) {}
    void close() {
        std::lock_guard<std::mutex> lock(mu);
        open = false;
        file.close();
    }
};

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    const size_t first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return "";
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

std::string extensionOf(const std::string& name) {
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? std::string() : lower(name.substr(dot));
}

bool isScript(const std::string& name) { return extensionOf(name) == ".as"; }

double nowSeconds() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string makeId() {
    const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "%04d%02d%02d-%02d%02d%02d",
                  tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    // A few random characters, so two uploads in the same second never share a folder. (Not a
    // frame: the deterministic-randomness rule is about what a render draws.)
    static std::mutex rngMutex;                          // uploads arrive on several threads
    std::lock_guard<std::mutex> lock(rngMutex);
    static std::mt19937 rng{ std::random_device{}() };
    static const char kAlphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
    std::string id = stamp;
    id += '-';
    for (int i = 0; i < 6; ++i) id += kAlphabet[rng() % (sizeof kAlphabet - 1)];
    return id;
}

// Names Windows keeps for devices: a file called con.as can never be written.
bool isReservedName(const std::string& part) {
    static const char* reserved[] = { "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5",
                                      "com6", "com7", "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5",
                                      "lpt6", "lpt7", "lpt8", "lpt9" };
    const size_t dot = part.find('.');
    const std::string base = lower(dot == std::string::npos ? part : part.substr(0, dot));
    for (const char* r : reserved)
        if (base == r) return true;
    return false;
}

// A safe path under the job folder from an uploaded name: a bare name, or folders below it.
// A client that sends a whole path ("C:\Users\me\reel.as", "/tmp/reel.as") means its last
// part; ".." is refused, so nothing lands outside the folder.
bool safeRelativePath(const std::string& name, std::string* out) {
    std::string s = name;
    for (char& c : s)
        if (c == '\\') c = '/';
    if (s.empty()) return false;
    if (s[0] == '/' || (s.size() >= 2 && s[1] == ':' && std::isalpha((unsigned char)s[0]))) {
        const size_t slash = s.find_last_of('/');
        s = slash == std::string::npos ? std::string() : s.substr(slash + 1);
    }
    std::vector<std::string> parts;
    for (size_t from = 0; from <= s.size();) {
        const size_t slash = s.find('/', from);
        std::string part = s.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
        const size_t first = part.find_first_not_of(' ');
        part = first == std::string::npos ? std::string() : part.substr(first);
        while (!part.empty() && part.back() == ' ') part.pop_back();
        if (part == "..") return false;                              // a step out of the folder, not a name to drop
        while (!part.empty() && part.back() == '.') part.pop_back();  // Windows drops a trailing dot anyway
        if (!part.empty()) {
            if (part.size() > 200 || isReservedName(part)) return false;
            for (char c : part)
                if ((unsigned char)c < 0x20 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                    return false;
            parts.push_back(part);
        }
        if (slash == std::string::npos) break;
        from = slash + 1;
    }
    if (parts.empty()) return false;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) *out += '/';
        *out += parts[i];
    }
    return true;
}

// One row of the renderer's `list`: "name   1280x720 @30fps  5.0s  audio=0".
std::vector<Composition> parseList(const std::string& output) {
    std::vector<Composition> out;
    std::istringstream in(output);
    for (std::string line; std::getline(in, line);) {
        if (line.find("fps") == std::string::npos) continue;
        std::istringstream row(line);
        std::string name, size, fps, seconds, audio;
        if (!(row >> name >> size >> fps >> seconds >> audio)) continue;
        Composition c;
        c.name = name;
        if (std::sscanf(size.c_str(), "%dx%d", &c.width, &c.height) != 2) continue;
        c.fps = std::atoi(fps.c_str() + (fps[0] == '@' ? 1 : 0));
        c.seconds = std::atof(seconds.c_str());
        c.audio = audio == "audio=1";
        if (!c.name.empty() && c.fps > 0) out.push_back(c);
    }
    return out;
}

// The last thing the renderer said that was not progress: the one-line reason it failed.
std::string lastErrorLine(const fs::path& logFile) {
    std::ifstream in(logFile, std::ios::binary);
    if (!in) return "";
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    in.seekg(size > 8192 ? size - 8192 : 0);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string last;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        line = trim(line);
        if (!line.empty() && line[0] != '[') last = line;
    }
    return last.size() > 400 ? last.substr(0, 400) + "..." : last;
}

} // namespace

Json toJson(const Composition& c) {
    Json::Object o;
    o.emplace_back("name", c.name);
    o.emplace_back("width", c.width);
    o.emplace_back("height", c.height);
    o.emplace_back("fps", c.fps);
    o.emplace_back("seconds", c.seconds);
    o.emplace_back("audio", c.audio);
    return Json(std::move(o));
}

JobStore::JobStore(Config config) : cfg_(std::move(config)) {
    cfg_.workers = std::max(1, cfg_.workers);
    std::error_code ec;
    fs::create_directories(jobsDir(), ec);

    // Jobs from an earlier run: finished ones stay, queued ones carry on, a render that was
    // running when the server stopped cannot be resumed.
    for (const auto& entry : fs::directory_iterator(jobsDir(), ec)) {
        if (!entry.is_directory(ec)) continue;
        auto job = std::make_shared<Job>();
        if (!load(entry.path() / "job.json", *job) || job->id != entry.path().filename().u8string()) continue;
        if (job->state == "running") {
            job->state = "failed";
            job->error = "interrupted: the server stopped while this job was rendering";
            job->finishedAt = nowSeconds();
            persist(*job);
        } else if (job->state == "queued") {
            queue_.push_back(job->id);
        }
        jobs_[job->id] = job;
    }
    for (int i = 0; i < cfg_.workers; ++i) workers_.emplace_back([this] { workerLoop(); });
}

JobStore::~JobStore() { shutdown(); }

void JobStore::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (stopping_) return;
        stopping_ = true;
        quitting_ = true;
        for (auto& [id, job] : jobs_)
            if (job->state == "running") job->cancel->store(true);
    }
    cv_.notify_all();
    for (auto& t : workers_)
        if (t.joinable()) t.join();
}

std::vector<std::string> JobStore::rendererCommand() const {
    // A job runs in its own folder, so a renderer or an argument that names a file next to
    // the server (a wrapper script, say) has to become an absolute path first.
    const auto absoluteOrSame = [](const std::string& path) {
        std::error_code ec;
        if (!fs::is_regular_file(path, ec)) return path;
        const fs::path absolute = fs::absolute(path, ec);
        return ec ? path : absolute.u8string();
    };
    std::vector<std::string> args{ absoluteOrSame(cfg_.renderer) };
    for (const std::string& arg : cfg_.rendererArgs) args.push_back(absoluteOrSame(arg));
    return args;
}

bool JobStore::create(const NewJob& request, std::string* id, int* status, std::string* error,
                      std::string* log, std::vector<Composition>* compositions) {
    *status = 400;
    if (request.files.empty()) { *error = "no files: upload a .as script"; return false; }

    std::vector<std::pair<std::string, std::string>> files;
    for (const auto& [name, bytes] : request.files) {
        std::string safe;
        if (!safeRelativePath(name, &safe)) { *error = "unsafe file name: " + name; return false; }
        for (const auto& f : files)
            if (f.first == safe) { *error = "two uploaded files are named " + safe; return false; }
        // The server writes these into the job folder itself and would overwrite the upload.
        const std::string kept = lower(safe.substr(0, safe.find('/')));
        if (kept == "job.json" || kept == "job.json.tmp" || kept == "log.txt" ||
            (kept == "props.json" && !trim(request.options.props).empty())) {
            *error = "the server uses the name " + kept + " itself: rename that file";
            return false;
        }
        files.emplace_back(safe, bytes);
    }
    if (std::none_of(files.begin(), files.end(), [](const auto& f) { return isScript(f.first); })) {
        *error = "the upload has no .as script";
        return false;
    }

    RenderOptions options = request.options;
    options.format = lower(trim(options.format));
    if (options.format != "mp4" && options.format != "prores" && options.format != "webm") {
        *error = "format must be mp4, prores or webm";
        return false;
    }
    if (options.crf < 0 || options.crf > 63) {
        *error = "crf must be between 1 and 63 (0 takes the renderer's default)";
        return false;
    }
    if (options.jobs < 1 || options.jobs > 32) { *error = "jobs must be between 1 and 32"; return false; }
    options.props = trim(options.props);
    if (!options.props.empty()) {
        try {
            if (!Json::parse(options.props).isObject()) throw std::runtime_error("it is not an object");
        } catch (const std::exception& e) {
            *error = std::string("props must be a JSON object: ") + e.what();
            return false;
        }
    }

    const std::string jobId = makeId();
    const fs::path dir = jobDir(jobId);
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) { *status = 500; *error = "cannot create the job folder: " + ec.message(); return false; }
    const auto discard = [&dir] { std::error_code ignored; fs::remove_all(dir, ignored); };

    for (const auto& [name, bytes] : files) {
        const fs::path target = dir / fs::u8path(name);
        fs::create_directories(target.parent_path(), ec);
        std::ofstream out(target, std::ios::binary);
        out.write(bytes.data(), (std::streamsize)bytes.size());
        out.close();
        if (!out) { discard(); *status = 500; *error = "cannot write " + name; return false; }
    }
    if (!options.props.empty()) {
        std::ofstream out(dir / "props.json", std::ios::binary);
        out << options.props;
        if (!out) { discard(); *status = 500; *error = "cannot write props.json"; return false; }
    }

    // What does the script define? This is also where one that does not compile says so.
    std::vector<std::string> args = rendererCommand();
    args.push_back("list");
    for (const auto& [name, bytes] : files)
        if (isScript(name)) { args.push_back("--script"); args.push_back(name); }
    auto output = std::make_shared<Capture>();
    const ProcResult run = runProcess(args, dir.u8string(), {},
                                      [output](const char* data, size_t size) { output->write(data, size); },
                                      &quitting_, cfg_.inspectTimeoutMs);
    const std::string listed = output->take(kLogTailBytes);
    {
        std::ofstream logFile(dir / "log.txt", std::ios::binary);
        logFile << listed;
    }
    *log = listed;

    if (!run.started) { discard(); *status = 500; *error = run.error; return false; }
    if (run.killed && quitting_) { discard(); *status = 503; *error = "the server is stopping"; return false; }
    if (run.killed) {
        discard();
        *status = 422;
        *error = "the script took longer than " + std::to_string(cfg_.inspectTimeoutMs / 1000) + " s to load";
        return false;
    }
    const std::vector<Composition> found = parseList(listed);
    if (run.exitCode != 0 || found.empty()) {
        discard();
        *status = 422;
        *error = found.empty() && run.exitCode == 0
            ? "the script defines no composition"
            : "the script did not load (the renderer exited with code " + std::to_string(run.exitCode) + ")";
        return false;
    }
    *compositions = found;

    const std::string wanted = trim(request.composition);
    const Composition* chosen = nullptr;
    if (!wanted.empty()) {
        for (const auto& c : found)
            if (c.name == wanted) chosen = &c;
        if (!chosen) {
            discard();
            *error = "the script has no composition named '" + wanted + "'";
            return false;
        }
    } else if (found.size() == 1) {
        chosen = &found[0];
    } else {
        discard();
        std::string names;
        for (const auto& c : found) {
            if (!names.empty()) names += ", ";
            names += c.name;
        }
        *error = "the script defines " + std::to_string(found.size()) + " compositions (" + names +
                 "): name one in 'composition'";
        return false;
    }

    auto job = std::make_shared<Job>();
    job->id = jobId;
    job->state = "queued";
    for (const auto& [name, bytes] : files) {
        job->files.push_back(name);
        if (job->script.empty() && isScript(name)) job->script = name;
    }
    job->compositions = found;
    job->composition = chosen->name;
    job->options = options;
    job->framesTotal = std::max(1, (int)std::lround(chosen->seconds * chosen->fps));
    job->createdAt = nowSeconds();
    {
        std::lock_guard<std::mutex> lock(mu_);
        persist(*job);
        jobs_[jobId] = job;
        queue_.push_back(jobId);
    }
    cv_.notify_one();
    *id = jobId;
    *status = 201;
    return true;
}

void JobStore::workerLoop() {
    for (;;) {
        std::shared_ptr<Job> job;
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait(lock, [&] { return stopping_ || !queue_.empty(); });
            if (stopping_) return;
            const std::string id = queue_.front();
            queue_.pop_front();
            const auto it = jobs_.find(id);
            if (it == jobs_.end() || it->second->state != "queued") continue;     // cancelled while it waited
            job = it->second;
            job->state = "running";
            job->startedAt = nowSeconds();
            persist(*job);
        }
        runJob(job);
    }
}

void JobStore::runJob(const std::shared_ptr<Job>& job) {
    const fs::path dir = jobDir(job->id);
    std::vector<std::string> args = rendererCommand();
    args.push_back("render");
    args.push_back(job->composition);
    for (const auto& name : job->files)
        if (isScript(name)) { args.push_back("--script"); args.push_back(name); }
    if (job->options.draft) args.push_back("--draft");
    if (job->options.format != "mp4") { args.push_back("--format"); args.push_back(job->options.format); }
    if (job->options.crf > 0) { args.push_back("--crf"); args.push_back(std::to_string(job->options.crf)); }
    if (job->options.jobs > 1) { args.push_back("--jobs"); args.push_back(std::to_string(job->options.jobs)); }
    if (!job->options.props.empty()) { args.push_back("--props"); args.push_back("@props.json"); }
    if (!cfg_.ffmpeg.empty()) { args.push_back("--ffmpeg"); args.push_back(cfg_.ffmpeg); }

    auto output = std::make_shared<RenderOutput>(dir / "log.txt");
    const auto onOutput = [this, job, output](const char* data, size_t size) {
        std::lock_guard<std::mutex> writing(output->mu);
        if (!output->open) return;
        if (output->file) { output->file.write(data, (std::streamsize)size); output->file.flush(); }
        for (size_t i = 0; i < size; ++i) {
            const char c = data[i] == '\r' ? '\n' : data[i];
            if (c == '\n') { parseProgress(output->pending, *job); output->pending.clear(); }
            else if (output->pending.size() < 4096) output->pending += c;
        }
        std::lock_guard<std::mutex> lock(mu_);
        job->logTail.append(data, size);
        if (job->logTail.size() > kLogTailBytes) job->logTail.erase(0, job->logTail.size() - kLogTailBytes);
    };
    const ProcResult run = runProcess(args, dir.u8string(), {}, onOutput, job->cancel.get(), 0);
    output->close();

    std::lock_guard<std::mutex> lock(mu_);
    job->finishedAt = nowSeconds();
    if (job->cancelRequested && run.killed) {     // a cancel that arrives after the last frame is too late
        job->state = "canceled";
        job->error = "canceled";
    } else if (!run.started) {
        job->state = "failed";
        job->error = run.error;
    } else if (run.killed) {
        job->state = "failed";
        job->error = "interrupted: the server stopped while this job was rendering";
    } else if (run.exitCode != 0) {
        job->state = "failed";
        const std::string line = lastErrorLine(dir / "log.txt");
        job->error = "the renderer exited with code " + std::to_string(run.exitCode) +
                     (line.empty() ? std::string() : ": " + line);
    } else {
        const std::string extension = job->options.format == "prores" ? ".mov"
                                    : job->options.format == "webm" ? ".webm" : ".mp4";
        const std::string relative = "out/" + job->composition + (job->options.draft ? "_draft" : "") + extension;
        std::error_code ec;
        const fs::path video = dir / fs::u8path(relative);
        if (fs::is_regular_file(video, ec)) {
            job->state = "done";
            job->framesDone = job->framesTotal;
            job->videoPath = relative;
            job->videoName = video.filename().u8string();
            job->videoSize = (long long)fs::file_size(video, ec);
        } else {
            job->state = "failed";
            job->error = "the renderer reported success but wrote no video at " + relative;
        }
    }
    if (job->deleteWhenDone) {
        std::error_code ec;
        fs::remove_all(dir, ec);
        jobs_.erase(job->id);
        return;
    }
    persist(*job);
}

void JobStore::parseProgress(const std::string& line, Job& job) const {
    const size_t open = line.find('[');
    if (open == std::string::npos) return;
    int done = 0, total = 0;
    if (std::sscanf(line.c_str() + open + 1, "%d/%d", &done, &total) != 2 || total <= 0) return;
    std::lock_guard<std::mutex> lock(mu_);
    job.framesTotal = total;
    job.framesDone = std::min(total, std::max(job.framesDone, done + 1));
}

Json JobStore::toJson(const Job& job, bool withLog) const {
    Json::Object o;
    o.emplace_back("id", job.id);
    o.emplace_back("state", job.state);
    o.emplace_back("script", job.script);
    Json::Array files;
    for (const auto& f : job.files) files.emplace_back(f);
    o.emplace_back("files", std::move(files));
    o.emplace_back("composition", job.composition);
    Json::Array compositions;
    for (const auto& c : job.compositions) compositions.emplace_back(srv::toJson(c));
    o.emplace_back("compositions", std::move(compositions));
    Json::Object options;
    options.emplace_back("format", job.options.format);
    options.emplace_back("draft", job.options.draft);
    options.emplace_back("crf", job.options.crf);
    options.emplace_back("jobs", job.options.jobs);
    o.emplace_back("options", std::move(options));
    Json::Object progress;
    progress.emplace_back("done", job.framesDone);
    progress.emplace_back("total", job.framesTotal);
    o.emplace_back("progress", std::move(progress));
    o.emplace_back("error", job.error);
    if (job.state == "done") {
        Json::Object video;
        video.emplace_back("url", "/api/jobs/" + job.id + "/video");
        video.emplace_back("name", job.videoName);
        video.emplace_back("bytes", (double)job.videoSize);
        o.emplace_back("video", std::move(video));
    }
    o.emplace_back("created_at", job.createdAt);
    o.emplace_back("started_at", job.startedAt);
    o.emplace_back("finished_at", job.finishedAt);
    if (withLog) o.emplace_back("log_tail", job.logTail);
    return Json(std::move(o));
}

Json JobStore::list() const {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<std::shared_ptr<Job>> all;
    for (const auto& [id, job] : jobs_) all.push_back(job);
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) {
        return a->createdAt != b->createdAt ? a->createdAt > b->createdAt : a->id > b->id;
    });
    Json::Array jobs;
    for (const auto& job : all) jobs.emplace_back(toJson(*job, false));
    Json::Object o;
    o.emplace_back("jobs", std::move(jobs));
    return Json(std::move(o));
}

bool JobStore::get(const std::string& id, Json* out) const {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = jobs_.find(id);
    if (it == jobs_.end()) return false;
    *out = toJson(*it->second, true);
    return true;
}

bool JobStore::cancel(const std::string& id) {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = jobs_.find(id);
    if (it == jobs_.end()) return false;
    Job& job = *it->second;
    if (job.state == "queued") {
        queue_.erase(std::remove(queue_.begin(), queue_.end(), id), queue_.end());
        job.state = "canceled";
        job.error = "canceled";
        job.finishedAt = nowSeconds();
        persist(job);
    } else if (job.state == "running") {
        job.cancelRequested = true;
        job.cancel->store(true);
    } else {
        return false;                       // it has already ended
    }
    return true;
}

bool JobStore::remove(const std::string& id) {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = jobs_.find(id);
    if (it == jobs_.end()) return false;
    Job& job = *it->second;
    if (job.state == "running") {           // the render removes its own folder when it ends
        job.cancelRequested = true;
        job.deleteWhenDone = true;
        job.cancel->store(true);
        return true;
    }
    queue_.erase(std::remove(queue_.begin(), queue_.end(), id), queue_.end());
    std::error_code ec;
    fs::remove_all(jobDir(id), ec);
    jobs_.erase(it);
    return true;
}

std::string JobStore::log(const std::string& id, size_t maxBytes) const {
    fs::path dir;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (jobs_.find(id) == jobs_.end()) return "";
        dir = jobDir(id);
    }
    std::ifstream in(dir / "log.txt", std::ios::binary);
    if (!in) return "";
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    in.seekg(size > (std::streamoff)maxBytes ? size - (std::streamoff)maxBytes : 0);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool JobStore::video(const std::string& id, std::string* path, std::string* name, long long* size) const {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = jobs_.find(id);
    if (it == jobs_.end() || it->second->state != "done" || it->second->videoPath.empty()) return false;
    const fs::path file = jobDir(id) / fs::u8path(it->second->videoPath);
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return false;
    *path = file.u8string();
    *name = it->second->videoName;
    *size = (long long)fs::file_size(file, ec);
    return true;
}

Json JobStore::stats() const {
    std::lock_guard<std::mutex> lock(mu_);
    int queued = 0, running = 0;
    for (const auto& [id, job] : jobs_) {
        if (job->state == "queued") ++queued;
        else if (job->state == "running") ++running;
    }
    Json::Object o;
    o.emplace_back("queued", queued);
    o.emplace_back("running", running);
    o.emplace_back("total", (int)jobs_.size());
    o.emplace_back("workers", cfg_.workers);
    return Json(std::move(o));
}

void JobStore::persist(const Job& job) const {
    Json::Object o;
    o.emplace_back("id", job.id);
    o.emplace_back("state", job.state);
    o.emplace_back("script", job.script);
    Json::Array files;
    for (const auto& f : job.files) files.emplace_back(f);
    o.emplace_back("files", std::move(files));
    Json::Array compositions;
    for (const auto& c : job.compositions) compositions.emplace_back(srv::toJson(c));
    o.emplace_back("compositions", std::move(compositions));
    o.emplace_back("composition", job.composition);
    Json::Object options;
    options.emplace_back("format", job.options.format);
    options.emplace_back("draft", job.options.draft);
    options.emplace_back("crf", job.options.crf);
    options.emplace_back("jobs", job.options.jobs);
    o.emplace_back("options", std::move(options));
    o.emplace_back("frames_done", job.framesDone);
    o.emplace_back("frames_total", job.framesTotal);
    o.emplace_back("error", job.error);
    o.emplace_back("video_path", job.videoPath);
    o.emplace_back("video_name", job.videoName);
    o.emplace_back("video_size", (double)job.videoSize);
    o.emplace_back("created_at", job.createdAt);
    o.emplace_back("started_at", job.startedAt);
    o.emplace_back("finished_at", job.finishedAt);

    const fs::path file = jobDir(job.id) / "job.json";
    fs::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary);
        out << Json(std::move(o)).dump();
    }
    std::error_code ec;
    fs::rename(temp, file, ec);
}

bool JobStore::load(const fs::path& file, Job& job) const {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::stringstream text;
    text << in.rdbuf();
    try {
        const Json j = Json::parse(text.str());
        if (!j.isObject()) return false;
        job.id = j.str("id", "");
        job.state = j.str("state", "");
        job.script = j.str("script", "");
        for (const Json& f : j["files"].asArray()) job.files.push_back(f.asString());
        for (const Json& c : j["compositions"].asArray()) {
            Composition comp;
            comp.name = c.str("name", "");
            comp.width = c.integer("width", 0);
            comp.height = c.integer("height", 0);
            comp.fps = c.integer("fps", 0);
            comp.seconds = c.num("seconds", 0);
            comp.audio = c.flag("audio", false);
            job.compositions.push_back(comp);
        }
        job.composition = j.str("composition", "");
        job.options.format = j["options"].str("format", "mp4");
        job.options.draft = j["options"].flag("draft", false);
        job.options.crf = j["options"].integer("crf", 0);
        job.options.jobs = j["options"].integer("jobs", 1);
        job.framesDone = j.integer("frames_done", 0);
        job.framesTotal = j.integer("frames_total", 0);
        job.error = j.str("error", "");
        job.videoPath = j.str("video_path", "");
        job.videoName = j.str("video_name", "");
        job.videoSize = (long long)j.num("video_size", 0);
        job.createdAt = j.num("created_at", 0);
        job.startedAt = j.num("started_at", 0);
        job.finishedAt = j.num("finished_at", 0);
    } catch (const std::exception&) {
        return false;
    }
    return !job.id.empty();
}

} // namespace srv
