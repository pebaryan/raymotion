// proc.hpp -- a child process whose merged stdout and stderr are streamed to a callback.
#pragma once
#include <atomic>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace srv {

using Env = std::vector<std::pair<std::string, std::string>>;

struct ProcResult {
    bool started = false;
    int exitCode = -1;      // the child's exit status once it ended
    bool killed = false;    // stopped by `cancel` or by the timeout
    std::string error;      // why it could not be started
};

// Runs args[0] with args[1..] in `cwd` (empty: inherit), with `env` added to the
// environment, and calls onOutput with everything the child writes to stdout or stderr,
// in order. Blocks until the child exits, or until `cancel` becomes true or `timeoutMs`
// elapses (0: no limit); then the whole process tree is killed.
ProcResult runProcess(const std::vector<std::string>& args, const std::string& cwd, const Env& env,
                      const std::function<void(const char*, size_t)>& onOutput,
                      const std::atomic<bool>* cancel = nullptr, int timeoutMs = 0);

} // namespace srv
