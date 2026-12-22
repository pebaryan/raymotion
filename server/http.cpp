// http.cpp -- the HTTP/1.1 server: sockets, one request per connection, Range aware files.
#include "http.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
using socklen_t = int;
#define SRV_CLOSE closesocket
#define SRV_SHUT_WR SD_SEND
#define SRV_SHUT_RDWR SD_BOTH
#else
#include <arpa/inet.h>
#include <csignal>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#define SRV_CLOSE close
#define SRV_SHUT_WR SHUT_WR
#define SRV_SHUT_RDWR SHUT_RDWR
#endif

namespace srv {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxHeadBytes = 64 * 1024;
constexpr int kMaxConnections = 64;
constexpr int kTimeoutMs = 120000;

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    const size_t first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return "";
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string percentDecode(const std::string& s, bool plusIsSpace) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            const int high = hexDigit(s[i + 1]), low = hexDigit(s[i + 2]);
            if (high >= 0 && low >= 0) { out += (char)(high * 16 + low); i += 2; continue; }
        }
        out += (s[i] == '+' && plusIsSpace) ? ' ' : s[i];
    }
    return out;
}

const char* reason(int status) {
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 202: return "Accepted";
    case 204: return "No Content";
    case 206: return "Partial Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    case 416: return "Range Not Satisfiable";
    case 422: return "Unprocessable Entity";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return status < 400 ? "OK" : "Error";
    }
}

bool sendAll(int fd, const char* data, size_t size) {
    while (size > 0) {
#ifdef _WIN32
        const int sent = send(fd, data, (int)std::min<size_t>(size, 1 << 20), 0);
#else
        const ssize_t sent = send(fd, data, size, MSG_NOSIGNAL);
#endif
        if (sent <= 0) return false;
        data += sent;
        size -= (size_t)sent;
    }
    return true;
}

bool receive(int fd, std::string& data) {
    char buffer[16384];
#ifdef _WIN32
    const int n = recv(fd, buffer, (int)sizeof buffer, 0);
#else
    const ssize_t n = recv(fd, buffer, sizeof buffer, 0);
#endif
    if (n <= 0) return false;
    data.append(buffer, (size_t)n);
    return true;
}

void setTimeout(int fd, int milliseconds) {
#ifdef _WIN32
    const DWORD ms = (DWORD)milliseconds;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof ms);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char*)&ms, sizeof ms);
#else
    const timeval tv{ milliseconds / 1000, (milliseconds % 1000) * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}

// After an early refusal: stop sending, let the client finish or give up, then close.
// Closing with unread data in the queue resets the connection, which can lose the very
// response the client has not read yet. `expected` is what the client still owes
// (kDrainUnknown when that is not known); the receive timeout ends one that never finishes.
constexpr size_t kDrainUnknown = size_t(-1);

void drainAndClose(int fd, size_t expected) {
    shutdown(fd, SRV_SHUT_WR);
    setTimeout(fd, 2000);
    char buffer[65536];
    for (size_t got = 0; got < expected;) {
        const size_t want = std::min<size_t>(sizeof buffer, expected - got);
#ifdef _WIN32
        const int n = recv(fd, buffer, (int)want, 0);
#else
        const ssize_t n = recv(fd, buffer, want, 0);
#endif
        if (n <= 0) break;
        got += (size_t)n;
    }
    SRV_CLOSE(fd);
}

// Fills `data` with the request head; returns where the head ends, or npos.
size_t readHead(int fd, std::string& data) {
    for (;;) {
        const size_t end = data.find("\r\n\r\n");
        if (end != std::string::npos) return end + 4;
        if (data.size() > kMaxHeadBytes) return std::string::npos;
        if (!receive(fd, data)) return std::string::npos;
    }
}

// A chunked body starting at data[pos]. False when it is malformed or over maxBytes.
bool readChunked(int fd, std::string& data, size_t pos, size_t maxBytes, std::string& body) {
    for (;;) {
        size_t eol = data.find("\r\n", pos);
        while (eol == std::string::npos) {
            if (data.size() - pos > 1024 || !receive(fd, data)) return false;   // a size line is short
            eol = data.find("\r\n", pos);
        }
        size_t size = 0;
        try { size = (size_t)std::stoull(data.substr(pos, eol - pos), nullptr, 16); }
        catch (const std::exception&) { return false; }
        pos = eol + 2;
        if (size == 0) return true;
        if (size > maxBytes - body.size()) return false;    // not body + size, which can wrap
        while (data.size() < pos + size + 2) if (!receive(fd, data)) return false;
        body.append(data, pos, size);
        pos += size + 2;
    }
}

// The request line and headers in data[0, headEnd). False when the line is unusable.
bool parseHead(const std::string& data, size_t headEnd, Request& req) {
    const size_t firstEnd = data.find("\r\n");
    if (firstEnd == std::string::npos || firstEnd > headEnd) return false;
    std::istringstream line(data.substr(0, firstEnd));
    std::string version;
    if (!(line >> req.method >> req.target >> version)) return false;

    for (size_t at = firstEnd + 2; at + 2 <= headEnd;) {
        const size_t eol = data.find("\r\n", at);
        if (eol == std::string::npos || eol >= headEnd - 2) break;       // the blank line that ends the head
        const std::string field = data.substr(at, eol - at);
        const size_t colon = field.find(':');
        if (colon != std::string::npos)
            req.headers[lower(trim(field.substr(0, colon)))] = trim(field.substr(colon + 1));
        at = eol + 2;
    }

    const size_t mark = req.target.find('?');
    req.path = percentDecode(mark == std::string::npos ? req.target : req.target.substr(0, mark), false);
    for (size_t from = mark == std::string::npos ? req.target.size() : mark + 1; from <= req.target.size();) {
        const size_t amp = req.target.find('&', from);
        const std::string pair = req.target.substr(from, amp == std::string::npos ? std::string::npos : amp - from);
        const size_t eq = pair.find('=');
        if (!pair.empty())
            req.query[percentDecode(eq == std::string::npos ? pair : pair.substr(0, eq), true)] =
                eq == std::string::npos ? std::string() : percentDecode(pair.substr(eq + 1), true);
        if (amp == std::string::npos) break;
        from = amp + 1;
    }
    return !req.path.empty();
}

void sendText(int fd, int status, const std::string& message) {
    const std::string text = "HTTP/1.1 " + std::to_string(status) + " " + reason(status) +
        "\r\nConnection: close\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: " +
        std::to_string(message.size()) + "\r\n\r\n" + message;
    sendAll(fd, text.data(), text.size());
}

// A download name is a file name, not a place for quotes or backslashes.
std::string quoteName(std::string name) {
    for (char& c : name)
        if (c == '"' || c == '\\' || (unsigned char)c < 0x20) c = '_';
    return name;
}

} // namespace

std::string Request::header(const std::string& name, const std::string& fallback) const {
    const auto it = headers.find(lower(name));
    return it == headers.end() ? fallback : it->second;
}

std::string Request::param(const std::string& name, const std::string& fallback) const {
    const auto it = query.find(name);
    return it == query.end() ? fallback : it->second;
}

HttpServer::HttpServer(Handler handler, size_t maxBodyBytes) : handler_(std::move(handler)), maxBody_(maxBodyBytes) {}

HttpServer::~HttpServer() { stop(); }

bool HttpServer::start(const std::string& host, int port, std::string* error) {
#ifdef _WIN32
    static const bool winsock = [] { WSADATA wsa; return WSAStartup(MAKEWORD(2, 2), &wsa) == 0; }();
    if (!winsock) { *error = "cannot start Winsock"; return false; }
#else
    std::signal(SIGPIPE, SIG_IGN);     // a client that goes away must not kill the server
#endif
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    addrinfo* found = nullptr;
    const std::string service = std::to_string(port);
    if (getaddrinfo(host.empty() ? nullptr : host.c_str(), service.c_str(), &hints, &found) != 0 || !found) {
        *error = "cannot resolve " + host;
        return false;
    }
    for (addrinfo* a = found; a; a = a->ai_next) {
        const int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
#ifdef _WIN32
        // SO_REUSEADDR would let a second server take this port and silently steal the
        // connections; and a render must not inherit the listening socket.
        const BOOL exclusive = TRUE;
        setsockopt(fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&exclusive, sizeof exclusive);
        SetHandleInformation((HANDLE)(uintptr_t)fd, HANDLE_FLAG_INHERIT, 0);
#else
        const int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
        if (bind(fd, a->ai_addr, (int)a->ai_addrlen) == 0 && listen(fd, 64) == 0) { listenFd_ = fd; break; }
        SRV_CLOSE(fd);
    }
    freeaddrinfo(found);
    if (listenFd_ < 0) {
        *error = "cannot listen on " + host + ":" + service + " (is the port in use?)";
        return false;
    }

    sockaddr_storage bound{};
    socklen_t length = sizeof bound;
    if (getsockname(listenFd_, (sockaddr*)&bound, &length) == 0)
        port_ = ntohs(bound.ss_family == AF_INET6 ? ((sockaddr_in6*)&bound)->sin6_port : ((sockaddr_in*)&bound)->sin_port);
    else
        port_ = port;

    running_ = true;
    acceptThread_ = std::thread([this, fd = listenFd_] { acceptLoop(fd); });
    return true;
}

void HttpServer::stop() {
    if (!running_.exchange(false)) return;
    if (listenFd_ >= 0) {
        shutdown(listenFd_, SRV_SHUT_RDWR);   // wakes accept() on every platform
        SRV_CLOSE(listenFd_);
        listenFd_ = -1;
    }
    if (acceptThread_.joinable()) acceptThread_.join();
    // Connections that are open finish on their own; give them a moment.
    for (int i = 0; i < 50 && active_.load() > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

void HttpServer::acceptLoop(int listenFd) {
    while (running_) {
        const int fd = accept(listenFd, nullptr, nullptr);
        if (fd < 0) {
            if (!running_) break;
            continue;                           // a reset, or the socket going away: not fatal
        }
        if (active_.fetch_add(1) >= kMaxConnections) {
            active_.fetch_sub(1);
            sendText(fd, 503, "too many connections");
            SRV_CLOSE(fd);
            continue;
        }
#ifndef _WIN32
        fcntl(fd, F_SETFD, FD_CLOEXEC);         // a render must not hold a client's connection open
#endif
        try {
            std::thread([this, fd] {
                // Anything thrown outside the handler (no memory for a body) ends this
                // connection, not the server.
                try { handleConnection(fd); }
                catch (...) { SRV_CLOSE(fd); }
                active_.fetch_sub(1);
            }).detach();
        } catch (const std::exception&) {
            active_.fetch_sub(1);
            SRV_CLOSE(fd);
        }
    }
}

void HttpServer::handleConnection(int fd) {
    setTimeout(fd, kTimeoutMs);
    std::string data;
    const size_t headEnd = readHead(fd, data);
    if (headEnd == std::string::npos) { SRV_CLOSE(fd); return; }

    Request req;
    if (!parseHead(data, headEnd, req)) { sendText(fd, 400, "bad request"); drainAndClose(fd, kDrainUnknown); return; }

    const std::string length = req.header("content-length");
    if (Response refusal; gate_ && !gate_(req, refusal)) {
        sendResponse(fd, req, refusal);
        size_t owed = length.empty() && req.header("transfer-encoding").empty() ? 0 : kDrainUnknown;
        try {
            if (!length.empty()) {
                const size_t bytes = (size_t)std::stoull(length), already = data.size() - headEnd;
                owed = bytes > already ? std::min(bytes - already, maxBody_) : 0;
            }
        } catch (const std::exception&) {}
        drainAndClose(fd, owed);
        return;
    }
    if (!length.empty()) {
        size_t bytes = 0;
        try { bytes = (size_t)std::stoull(length); }
        catch (const std::exception&) { sendText(fd, 400, "bad Content-Length"); drainAndClose(fd, kDrainUnknown); return; }
        if (bytes > maxBody_) {
            sendText(fd, 413, "the upload is larger than this server accepts (" +
                     std::to_string(maxBody_ / (1024 * 1024)) + " MB)");
            const size_t already = data.size() - headEnd;         // body bytes that arrived with the head
            drainAndClose(fd, bytes > already ? bytes - already : 0);
            return;
        }
        if (lower(req.header("expect")).find("100-continue") != std::string::npos) {
            static const char kContinue[] = "HTTP/1.1 100 Continue\r\n\r\n";
            sendAll(fd, kContinue, sizeof kContinue - 1);
        }
        while (data.size() < headEnd + bytes) if (!receive(fd, data)) { SRV_CLOSE(fd); return; }
        req.body = data.substr(headEnd, bytes);
    } else if (lower(req.header("transfer-encoding")).find("chunked") != std::string::npos) {
        std::string body;
        if (!readChunked(fd, data, headEnd, maxBody_, body)) {
            sendText(fd, 400, "bad chunked body, or larger than this server accepts");
            drainAndClose(fd, kDrainUnknown);
            return;
        }
        req.body = std::move(body);
    }

    Response res;
    try {
        handler_(req, res);
    } catch (const std::exception& e) {
        res = Response();
        res.status = 500;
        res.body = std::string("internal error: ") + e.what();
    }
    sendResponse(fd, req, res);
    SRV_CLOSE(fd);
}

void HttpServer::sendResponse(int fd, const Request& req, const Response& res) {
    const bool headOnly = req.method == "HEAD";
    long long from = 0, to = 0, size = 0;
    bool partial = false;
    std::ifstream file;

    if (!res.filePath.empty()) {
        file.open(fs::u8path(res.filePath), std::ios::binary);
        if (!file) { sendText(fd, 404, "the file is gone"); return; }
        file.seekg(0, std::ios::end);
        size = (long long)file.tellg();
        from = 0;
        to = size > 0 ? size - 1 : 0;

        // One byte range, so a browser can seek the video. Anything else gets the whole file.
        const std::string range = lower(req.header("range"));
        if (size > 0 && range.compare(0, 6, "bytes=") == 0) {
            const std::string spec = range.substr(6);
            const size_t dash = spec.find('-');
            long long first = 0, last = -1;
            bool parsed = dash != std::string::npos && spec.find(',') == std::string::npos;   // one range
            if (parsed) {
                try {
                    const std::string a = spec.substr(0, dash), b = spec.substr(dash + 1);
                    if (a.empty()) {                                    // the last N bytes
                        const long long count = std::stoll(b);
                        first = count > 0 ? std::max(0LL, size - count) : size;     // "-0" asks for nothing
                        last = size - 1;
                    } else {
                        first = std::stoll(a);
                        last = b.empty() ? size - 1 : std::min(std::stoll(b), size - 1);
                    }
                } catch (const std::exception&) { parsed = false; }
            }
            if (parsed && first < 0) parsed = false;                    // not a range at all: the whole file
            if (parsed && (first > last || first >= size)) {
                const std::string text = "HTTP/1.1 416 Range Not Satisfiable\r\nConnection: close\r\n"
                                         "Content-Range: bytes */" + std::to_string(size) + "\r\nContent-Length: 0\r\n\r\n";
                sendAll(fd, text.data(), text.size());
                return;
            }
            if (parsed) { from = first; to = last; partial = true; }
        }
    }

    std::string head = "HTTP/1.1 " + std::to_string(partial ? 206 : res.status) + " " + reason(partial ? 206 : res.status) +
        "\r\nConnection: close\r\nContent-Type: " + res.contentType + "\r\nX-Content-Type-Options: nosniff\r\n";
    for (const auto& [name, value] : res.headers) head += name + ": " + value + "\r\n";

    if (res.filePath.empty()) {
        head += "Content-Length: " + std::to_string(res.body.size()) + "\r\n\r\n";
        if (!headOnly) head += res.body;
        sendAll(fd, head.data(), head.size());
        return;
    }

    head += "Accept-Ranges: bytes\r\n";
    if (partial)
        head += "Content-Range: bytes " + std::to_string(from) + "-" + std::to_string(to) + "/" + std::to_string(size) + "\r\n";
    if (!res.downloadName.empty())
        head += "Content-Disposition: attachment; filename=\"" + quoteName(res.downloadName) + "\"\r\n";
    head += "Content-Length: " + std::to_string(size > 0 ? to - from + 1 : 0) + "\r\n\r\n";
    if (!sendAll(fd, head.data(), head.size()) || headOnly) return;

    file.clear();
    file.seekg(from);
    std::vector<char> buffer(65536);
    for (long long left = to - from + 1; left > 0;) {
        file.read(buffer.data(), (std::streamsize)std::min<long long>(left, (long long)buffer.size()));
        const std::streamsize got = file.gcount();
        if (got <= 0 || !sendAll(fd, buffer.data(), (size_t)got)) break;
        left -= got;
    }
}

} // namespace srv
