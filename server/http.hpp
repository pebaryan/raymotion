// http.hpp -- a small HTTP/1.1 server for local tools: one thread per connection, one
// request per connection, in-memory or file (Range aware) responses.
#pragma once
#include <atomic>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace srv {

struct Request {
    std::string method;
    std::string target;                                    // as sent
    std::string path;                                      // percent-decoded
    std::map<std::string, std::string> query;              // percent-decoded
    std::map<std::string, std::string> headers;            // lower-case names
    std::string body;

    std::string header(const std::string& name, const std::string& fallback = "") const;
    std::string param(const std::string& name, const std::string& fallback = "") const;
};

struct Response {
    int status = 200;
    std::string contentType = "text/plain; charset=utf-8";
    std::string body;                                      // sent when filePath is empty
    std::string filePath;                                  // streamed from disk, Range aware
    std::string downloadName;                              // non-empty: Content-Disposition: attachment
    std::vector<std::pair<std::string, std::string>> headers;
};

using Handler = std::function<void(const Request&, Response&)>;
// Sees the request line and headers before the body is read. False refuses the request
// with the response it filled in.
using Gate = std::function<bool(const Request&, Response&)>;

class HttpServer {
public:
    HttpServer(Handler handler, size_t maxBodyBytes);
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    void setGate(Gate gate) { gate_ = std::move(gate); }      // before start()

    // Binds, listens and accepts on a background thread. False with `error` set when the
    // address is unusable. Port 0 picks a free one; port() then reports it.
    bool start(const std::string& host, int port, std::string* error);
    // Closes the listening socket and waits briefly for open connections to finish.
    void stop();

    int port() const { return port_; }

private:
    void acceptLoop(int listenFd);
    void handleConnection(int fd);
    void sendResponse(int fd, const Request& req, const Response& res);

    Handler handler_;
    Gate gate_;
    size_t maxBody_;
    int listenFd_ = -1;
    int port_ = 0;
    std::atomic<bool> running_{false};
    std::atomic<int> active_{0};
    std::thread acceptThread_;
};

} // namespace srv
