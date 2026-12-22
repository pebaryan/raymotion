// raymotion_server -- an HTTP API and a minimal web UI that render runtime scripts.
//
// The same executable is the renderer: `raymotion_server render ...` (any CLI verb) runs the
// raymotion command line, so every job is a child process of this one. A script that crashes
// or hangs takes down its own render, never the server.
//
//   raymotion_server [--host ADDR] [--port N] [--workdir DIR] [--workers N]
//                    [--renderer PATH] [--ffmpeg PATH] [--api-key KEY] [--max-upload MB]
#include "http.hpp"
#include "jobs.hpp"
#include "multipart.hpp"
#include "platform.hpp"
#include "rmtn/cli.hpp"
#include "rmtn/json.hpp"

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Generated from server/web/index.html at build time.
extern const unsigned char kServerIndexHtml[];
extern const std::size_t kServerIndexHtml_size;

namespace fs = std::filesystem;
using rmtn::Json;
using namespace srv;

namespace {

std::atomic<bool> gStop{ false };

// The raymotion command line, so this executable can render for itself.
bool isCliVerb(const char* word) {
    static const char* verbs[] = { "list", "render", "still", "preview", "props", "prefabs", "audiocheck", "help" };
    for (const char* verb : verbs)
        if (!std::strcmp(word, verb)) return true;
    return false;
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    const size_t first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return "";
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

bool parseNumber(const char* text, long low, long high, long* out) {
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (end == text || *end || value < low || value > high) return false;
    *out = value;
    return true;
}

void usage() {
    puts("usage: raymotion_server [options]");
    puts("  --host ADDR        address to listen on (default 127.0.0.1; 0.0.0.0 exposes it to the network)");
    puts("  --port N           port (default 8080; 0 picks a free one)");
    puts("  --workdir DIR      where uploads and renders are kept (default out/render-server)");
    puts("  --workers N        renders running at once (default 1)");
    puts("  --renderer PATH    render with another build of the host instead of this executable");
    puts("  --renderer-arg A   an argument for that renderer, before its verb (repeatable)");
    puts("  --ffmpeg PATH      ffmpeg for every render (default: the renderer's own lookup)");
    puts("  --api-key KEY      require 'Authorization: Bearer KEY' (or ?key=KEY) on /api");
    puts("  --max-upload MB    largest upload accepted (default 256)");
    puts("");
    puts("raymotion_server list|render|still|preview|props|prefabs|audiocheck ...   the raymotion command line");
}

struct Options {
    std::string host = "127.0.0.1";
    int port = 8080;
    std::string workdir = "out/render-server";
    int workers = 1;
    std::string renderer, ffmpeg, apiKey;
    std::vector<std::string> rendererArgs;
    size_t maxUploadMB = 256;
};

struct Context {
    JobStore& store;
    std::string apiKey;
    size_t maxUpload;
    std::string host;           // --host
};

void sendJson(Response& res, int status, const Json& body) {
    res.status = status;
    res.contentType = "application/json";
    res.headers.emplace_back("Cache-Control", "no-store");
    res.body = body.dump();
}

void sendError(Response& res, int status, const std::string& message) {
    Json::Object o;
    o.emplace_back("error", message);
    sendJson(res, status, Json(std::move(o)));
}

bool sameSecret(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}

bool authorized(const Request& req, const std::string& key) {
    const std::string auth = req.header("authorization");
    if (auth.size() > 7 && lower(auth.substr(0, 7)) == "bearer " && sameSecret(auth.substr(7), key)) return true;
    if (sameSecret(req.header("x-api-key"), key)) return true;
    return sameSecret(req.param("key"), key);       // for a <video> or a download link
}

// The name in a Host header, without its port.
std::string hostName(const std::string& host) {
    if (!host.empty() && host[0] == '[') return host.substr(0, host.find(']') + 1);
    return host.substr(0, host.find(':'));
}

// A name that no one else's DNS can point at this machine: localhost, an address, or --host.
bool ownName(const std::string& name, const std::string& boundHost) {
    if (name == "localhost" || name == lower(boundHost)) return true;
    if (!name.empty() && name[0] == '[') return true;                       // an IPv6 address
    return !name.empty() && name.find_first_not_of("0123456789.") == std::string::npos;
}

// An uploaded script runs as code here, so who is asking is settled before anything is read.
// A browser will post a form to this server from any web page the user has open, and a page
// can point its own DNS name at 127.0.0.1; neither may reach the API.
bool admit(const Request& req, Response& res, const Context& ctx) {
    const std::string host = lower(req.header("host"));
    if (ctx.apiKey.empty() && !host.empty() && !ownName(hostName(host), ctx.host)) {
        sendError(res, 403, "unknown host name '" + hostName(host) + "': use localhost or the address, or set --api-key");
        return false;
    }
    if (req.path.compare(0, 5, "/api/") != 0) return true;
    const std::string origin = lower(req.header("origin"));
    if (!origin.empty() && origin != "http://" + host && origin != "https://" + host) {
        sendError(res, 403, "requests from other web sites are refused");
        return false;
    }
    if (!ctx.apiKey.empty() && !authorized(req, ctx.apiKey)) {
        res.headers.emplace_back("WWW-Authenticate", "Bearer");
        sendError(res, 401, "an API key is required: send 'Authorization: Bearer <key>'");
        return false;
    }
    return true;
}

std::string videoType(const std::string& name) {
    const size_t dot = name.rfind('.');
    const std::string extension = dot == std::string::npos ? "" : lower(name.substr(dot));
    if (extension == ".mov") return "video/quicktime";
    if (extension == ".webm") return "video/webm";
    return "video/mp4";
}

std::string scalarText(const Json& value) {
    if (value.isString()) return value.asString();
    if (value.isNumber() || value.isBool()) return value.dump();
    return "";
}

// The render options from form fields (multipart) or JSON members (same names).
bool readOptions(const std::map<std::string, std::string>& fields, NewJob& job, std::string* error) {
    const auto text = [&](const char* key) {
        const auto it = fields.find(key);
        return it == fields.end() ? std::string() : trim(it->second);
    };
    job.composition = text("composition");
    if (const std::string format = lower(text("format")); !format.empty()) job.options.format = format;
    const std::string draft = lower(text("draft"));
    job.options.draft = draft == "1" || draft == "true" || draft == "on" || draft == "yes";
    const std::pair<const char*, int*> numbers[] = { { "crf", &job.options.crf }, { "jobs", &job.options.jobs } };
    for (const auto& [key, target] : numbers) {
        const std::string value = text(key);
        if (value.empty()) continue;
        try { *target = std::stoi(value); }
        catch (const std::exception&) { *error = std::string(key) + " must be a whole number"; return false; }
    }
    job.options.props = text("props");
    return true;
}

void createJob(const Request& req, Response& res, Context& ctx) {
    std::map<std::string, std::string> fields;
    std::vector<std::pair<std::string, std::string>> files;
    const std::string boundary = multipartBoundary(req.header("content-type"));
    if (!boundary.empty()) {
        std::vector<FormPart> parts;
        std::string problem;
        if (!parseMultipart(req.body, boundary, parts, &problem)) {
            sendError(res, 400, "bad multipart body: " + problem);
            return;
        }
        for (FormPart& part : parts) {
            if (!part.filename.empty()) files.emplace_back(part.filename, std::move(part.value));
            else fields[part.name] = std::move(part.value);
        }
    } else if (lower(req.header("content-type")).find("application/json") != std::string::npos) {
        Json body;
        try { body = Json::parse(req.body); }
        catch (const std::exception& e) { sendError(res, 400, std::string("bad JSON: ") + e.what()); return; }
        if (!body.isObject()) { sendError(res, 400, "the JSON body must be an object"); return; }
        for (const auto& [key, value] : body.asObject()) {
            if (key == "props") fields[key] = value.isString() ? value.asString() : value.dump();
            else fields[key] = scalarText(value);
        }
    } else {
        sendError(res, 415, "send multipart/form-data (files) or application/json (script source)");
        return;
    }
    // A script sent as text (`script` field or JSON member) is a file like any other.
    if (const auto script = fields.find("script"); script != fields.end() && !script->second.empty()) {
        const auto named = fields.find("filename");
        files.emplace_back(named != fields.end() && !trim(named->second).empty() ? named->second : "script.as",
                           script->second);
    }

    NewJob job;
    job.files = std::move(files);
    std::string problem;
    if (!readOptions(fields, job, &problem)) { sendError(res, 400, problem); return; }

    std::string id, log;
    int status = 400;
    std::vector<Composition> compositions;
    if (!ctx.store.create(job, &id, &status, &problem, &log, &compositions)) {
        Json::Object o;
        o.emplace_back("error", problem);
        if (!log.empty()) o.emplace_back("log", log);
        if (!compositions.empty()) {
            Json::Array names;
            for (const auto& c : compositions) names.emplace_back(toJson(c));
            o.emplace_back("compositions", std::move(names));
        }
        sendJson(res, status, Json(std::move(o)));
        return;
    }
    Json created;
    ctx.store.get(id, &created);
    res.headers.emplace_back("Location", "/api/jobs/" + id);
    sendJson(res, 201, created);
}

void handle(const Request& req, Response& res, Context& ctx) {
    const std::string& path = req.path;
    const bool read = req.method == "GET" || req.method == "HEAD";

    if (path == "/" || path == "/index.html") {
        if (!read) { sendError(res, 405, "use GET"); return; }
        res.contentType = "text/html; charset=utf-8";
        res.headers.emplace_back("Cache-Control", "no-cache");
        res.body.assign((const char*)kServerIndexHtml, kServerIndexHtml_size);
        return;
    }
    if (path == "/favicon.ico") { res.status = 204; return; }
    if (path.compare(0, 5, "/api/") != 0) { sendError(res, 404, "not found"); return; }

    if (path == "/api/health") {
        if (!read) { sendError(res, 405, "use GET"); return; }
        Json::Object o;
        o.emplace_back("status", "ok");
        o.emplace_back("renderer", ctx.store.renderer());
        o.emplace_back("jobs", ctx.store.stats());
        o.emplace_back("auth", !ctx.apiKey.empty());
        o.emplace_back("max_upload_bytes", (double)ctx.maxUpload);
        sendJson(res, 200, Json(std::move(o)));
        return;
    }
    if (path == "/api/jobs") {
        if (read) { sendJson(res, 200, ctx.store.list()); return; }
        if (req.method == "POST") { createJob(req, res, ctx); return; }
        sendError(res, 405, "use GET or POST");
        return;
    }

    const std::string prefix = "/api/jobs/";
    if (path.compare(0, prefix.size(), prefix) != 0) { sendError(res, 404, "not found"); return; }
    const std::string rest = path.substr(prefix.size());
    const size_t slash = rest.find('/');
    const std::string id = rest.substr(0, slash);
    const std::string tail = slash == std::string::npos ? std::string() : rest.substr(slash);
    if (id.empty() || id.find_first_not_of("0123456789abcdefghjkmnpqrstuvwxyz-") != std::string::npos) {
        sendError(res, 404, "no such job");
        return;
    }

    if (tail.empty()) {
        if (read) {
            Json job;
            if (!ctx.store.get(id, &job)) { sendError(res, 404, "no such job"); return; }
            sendJson(res, 200, job);
        } else if (req.method == "DELETE") {
            if (!ctx.store.remove(id)) { sendError(res, 404, "no such job"); return; }
            res.status = 204;
            res.body.clear();
        } else {
            sendError(res, 405, "use GET or DELETE");
        }
        return;
    }
    if (tail == "/log" && read) {
        Json job;
        if (!ctx.store.get(id, &job)) { sendError(res, 404, "no such job"); return; }
        res.contentType = "text/plain; charset=utf-8";
        res.body = ctx.store.log(id, 1 << 20);
        return;
    }
    if (tail == "/video" && read) {
        std::string file, name;
        long long size = 0;
        if (!ctx.store.video(id, &file, &name, &size)) { sendError(res, 404, "this job has no video"); return; }
        res.contentType = videoType(name);
        res.filePath = file;
        if (req.param("download") == "1") res.downloadName = name;
        return;
    }
    if (tail == "/cancel" && req.method == "POST") {
        Json job;
        if (!ctx.store.get(id, &job)) { sendError(res, 404, "no such job"); return; }
        if (!ctx.store.cancel(id)) { sendError(res, 409, "this job is not waiting or running"); return; }
        ctx.store.get(id, &job);
        sendJson(res, 200, job);
        return;
    }
    sendError(res, 404, "not found");
}

} // namespace

int main(int argc, const char** argv) {
    if (argc > 1 && isCliVerb(argv[1]))
        return rmtn::runCli(argc, argv, [](rmtn::Registry&) {});      // argv[0] is this executable

    Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
        long number = 0;
        // Takes this option's value, or says that it has none.
        const auto take = [&] {
            if (value) { ++i; return true; }
            fprintf(stderr, "raymotion_server: %s needs a value\n", arg.c_str());
            return false;
        };
        const auto within = [&](long low, long high) {
            if (parseNumber(value, low, high, &number)) return true;
            fprintf(stderr, "raymotion_server: %s must be between %ld and %ld\n", arg.c_str(), low, high);
            return false;
        };
        if (arg == "--host") { if (!take()) return 1; opt.host = value; }
        else if (arg == "--port") { if (!take() || !within(0, 65535)) return 1; opt.port = (int)number; }
        else if (arg == "--workdir") { if (!take()) return 1; opt.workdir = value; }
        else if (arg == "--workers") { if (!take() || !within(1, 64)) return 1; opt.workers = (int)number; }
        else if (arg == "--renderer") { if (!take()) return 1; opt.renderer = value; }
        else if (arg == "--renderer-arg") { if (!take()) return 1; opt.rendererArgs.push_back(value); }
        else if (arg == "--ffmpeg") { if (!take()) return 1; opt.ffmpeg = value; }
        else if (arg == "--api-key") { if (!take()) return 1; opt.apiKey = value; }
        else if (arg == "--max-upload") { if (!take() || !within(1, 65536)) return 1; opt.maxUploadMB = (size_t)number; }
        else if (arg == "-h" || arg == "--help") { usage(); return 0; }
        else {
            fprintf(stderr, "raymotion_server: unknown option %s\n", arg.c_str());
            usage();
            return 1;
        }
    }
    if (opt.renderer.empty()) opt.renderer = executablePath(argc > 0 ? argv[0] : nullptr);

    JobStore::Config config;
    config.workdir = fs::u8path(opt.workdir);
    config.renderer = opt.renderer;
    config.rendererArgs = opt.rendererArgs;
    config.ffmpeg = opt.ffmpeg.empty() ? std::string() : fs::absolute(fs::u8path(opt.ffmpeg)).u8string();
    config.workers = opt.workers;
    JobStore store(std::move(config));

    Context ctx{ store, opt.apiKey, opt.maxUploadMB * 1024 * 1024, opt.host };
    HttpServer http([&ctx](const Request& req, Response& res) { handle(req, res, ctx); }, ctx.maxUpload);
    http.setGate([&ctx](const Request& req, Response& res) { return admit(req, res, ctx); });
    installStopHandler(gStop);
    std::string error;
    if (!http.start(opt.host, opt.port, &error)) {
        fprintf(stderr, "raymotion_server: %s\n", error.c_str());
        return 1;
    }

    printf("raymotion_server listening on http://%s:%d\n", opt.host.c_str(), http.port());
    printf("  renderer  %s\n", opt.renderer.c_str());
    printf("  workdir   %s\n", fs::absolute(fs::u8path(opt.workdir)).u8string().c_str());
    printf("  workers   %d\n", opt.workers);
    if (!opt.apiKey.empty()) printf("  api key   required\n");
    if (opt.host != "127.0.0.1" && opt.host != "localhost" && opt.host != "::1")
        printf("warning: uploaded scripts run as code on this machine, so anyone who can reach this\n"
               "         port can run theirs. Use --api-key, or keep --host 127.0.0.1.\n");
    fflush(stdout);

    while (!gStop) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    store.shutdown();       // first: it also ends a script that a request is still loading
    http.stop();
    printf("raymotion_server stopped\n");
    return 0;
}
