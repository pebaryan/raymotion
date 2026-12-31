// jobs.hpp -- render jobs: uploaded runtime scripts, rendered by the host in the background.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "rmtn/json.hpp"

namespace srv {

struct Composition {
    std::string name;
    int width = 0, height = 0, fps = 0;
    double seconds = 0;
    bool audio = false;
};

struct RenderOptions {
    std::string format = "mp4";     // mp4 | prores | webm
    bool draft = false;             // half size, no supersampling
    int crf = 0;                    // 0: the renderer's default
    int jobs = 1;                   // --jobs: parallel chunks
    std::string props;              // a JSON object as text ("" for none)
};

struct Job {
    std::string id;
    std::string state;              // queued | running | done | failed | canceled
    std::string script;             // the first uploaded .as file
    std::vector<std::string> files; // everything uploaded, relative to the job folder
    std::vector<Composition> compositions;
    std::string composition;        // the one being rendered
    RenderOptions options;
    int framesDone = 0, framesTotal = 0;
    std::string error;
    std::string videoPath;          // relative to the job folder
    std::string videoName;          // what the download is called
    long long videoSize = 0;
    double createdAt = 0, startedAt = 0, finishedAt = 0;
    std::string logTail;            // the last lines of the renderer's output

    // Not saved.
    std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>>(false);
    bool cancelRequested = false;
    bool deleteWhenDone = false;
};

struct NewJob {
    std::vector<std::pair<std::string, std::string>> files;   // uploaded name -> bytes
    std::string composition;                                  // "" for the only one
    RenderOptions options;
};

rmtn::Json toJson(const Composition& c);

class JobStore {
public:
    struct Config {
        std::filesystem::path workdir;
        std::string renderer;                  // the executable that runs list/render
        std::vector<std::string> rendererArgs; // arguments before the verb
        std::string ffmpeg;                    // "" for the renderer's own lookup
        int workers = 1;
        int inspectTimeoutMs = 60000;
    };

    explicit JobStore(Config config);
    ~JobStore();
    JobStore(const JobStore&) = delete;
    JobStore& operator=(const JobStore&) = delete;

    // Writes the upload into a new job folder, asks the renderer what the script defines
    // and queues the render. True with the new job's id. False with `status` (the HTTP
    // status to answer with), `error`, and where useful `log` and `compositions`.
    bool create(const NewJob& request, std::string* id, int* status, std::string* error,
                std::string* log, std::vector<Composition>* compositions);

    rmtn::Json list() const;                                 // every job, newest first
    bool get(const std::string& id, rmtn::Json* out) const;  // one job, with its log tail
    bool cancel(const std::string& id);
    bool remove(const std::string& id);
    std::string log(const std::string& id, size_t maxBytes) const;
    bool video(const std::string& id, std::string* path, std::string* name, long long* size) const;
    rmtn::Json stats() const;
    const std::string& renderer() const { return cfg_.renderer; }
    void shutdown();                                         // stops what is rendering

private:
    std::filesystem::path jobsDir() const { return cfg_.workdir / "jobs"; }
    std::filesystem::path jobDir(const std::string& id) const { return jobsDir() / id; }
    std::vector<std::string> rendererCommand() const;
    void workerLoop();
    void runJob(const std::shared_ptr<Job>& job);
    void parseProgress(const std::string& line, Job& job) const;
    void persist(const Job& job) const;
    bool load(const std::filesystem::path& file, Job& job) const;
    rmtn::Json toJson(const Job& job, bool withLog) const;

    Config cfg_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::map<std::string, std::shared_ptr<Job>> jobs_;
    std::deque<std::string> queue_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
    std::atomic<bool> quitting_{ false };                    // ends a `list` that create() is waiting on
};

} // namespace srv
