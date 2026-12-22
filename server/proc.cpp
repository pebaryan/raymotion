// proc.cpp -- starting a child process with a pipe, and stopping its whole tree on request.
#include "proc.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace srv {
namespace {

#ifdef _WIN32
std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

// Quoting rules of the Windows CRT command-line parser.
std::wstring commandLine(const std::vector<std::string>& args) {
    std::wstring out;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) out += L' ';
        const std::wstring a = widen(args[i]);
        out += L'"';
        const wchar_t kSlash = 92;   // backslash, spelled as a number to keep escaping out of it
        size_t slashes = 0;
        for (wchar_t ch : a) {
            if (ch == kSlash) { ++slashes; continue; }
            out.append(slashes * (ch == L'"' ? 2 : 1), kSlash);
            if (ch == L'"') out += kSlash;
            out += ch;
            slashes = 0;
        }
        out.append(slashes * 2, kSlash);
        out += L'"';
    }
    return out;
}

std::wstring nameOf(const std::wstring& entry) {
    const size_t eq = entry.find(L'=');
    return eq == std::wstring::npos ? entry : entry.substr(0, eq);
}

// The parent's environment as the block CreateProcessW takes, with `env` applied.
std::wstring environmentBlock(const Env& env) {
    std::vector<std::wstring> entries;
    if (LPWCH raw = GetEnvironmentStringsW()) {
        for (LPWCH p = raw; *p; p += wcslen(p) + 1) entries.emplace_back(p);
        FreeEnvironmentStringsW(raw);
    }
    for (const auto& [key, value] : env) {
        const std::wstring name = widen(key);
        entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const std::wstring& e) {
            return _wcsicmp(nameOf(e).c_str(), name.c_str()) == 0;
        }), entries.end());
        entries.push_back(name + L'=' + widen(value));
    }
    std::sort(entries.begin(), entries.end(), [](const std::wstring& a, const std::wstring& b) {
        return _wcsicmp(nameOf(a).c_str(), nameOf(b).c_str()) < 0;
    });
    std::wstring block;
    for (const auto& e : entries) { block += e; block.push_back(L'\0'); }
    block.push_back(L'\0');
    return block;
}
#endif

} // namespace

ProcResult runProcess(const std::vector<std::string>& args, const std::string& cwd, const Env& env,
                      const std::function<void(const char*, size_t)>& onOutput,
                      const std::atomic<bool>* cancel, int timeoutMs) {
    ProcResult result;
    if (args.empty()) { result.error = "no command"; return result; }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    const auto stopRequested = [&] {
        return (cancel && cancel->load()) || (timeoutMs > 0 && std::chrono::steady_clock::now() >= deadline);
    };
    // The reader keeps its own copies, so a pipe a stray grandchild holds open cannot
    // outlive this call's stack.
    auto sink = std::make_shared<std::function<void(const char*, size_t)>>(onOutput);
    auto reading = std::make_shared<std::atomic<bool>>(true);

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{ sizeof sa, nullptr, TRUE };
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &sa, 0)) { result.error = "cannot create a pipe"; return result; }
    SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);

    // A job object, so stopping the render also stops its ffmpeg and its --jobs workers.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)) {
            CloseHandle(job);
            job = nullptr;
        }
    }

    // The child inherits the pipe and nothing else. Every other handle the server holds (its log
    // files, its listening socket, its console) would otherwise be copied into the render, where
    // it keeps a file locked or a pipe open after the server has stopped.
    SIZE_T attributeBytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeBytes);
    std::vector<char> attributeBuffer(attributeBytes);
    const LPPROC_THREAD_ATTRIBUTE_LIST attributes = (LPPROC_THREAD_ATTRIBUTE_LIST)attributeBuffer.data();
    const bool scoped = attributes && InitializeProcThreadAttributeList(attributes, 1, 0, &attributeBytes) &&
                        UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                                  &writeEnd, sizeof writeEnd, nullptr, nullptr);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = scoped ? sizeof si : sizeof si.StartupInfo;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nullptr;                 // a render reads nothing
    si.StartupInfo.hStdOutput = writeEnd;
    si.StartupInfo.hStdError = writeEnd;
    si.lpAttributeList = scoped ? attributes : nullptr;
    PROCESS_INFORMATION pi{};
    std::wstring command = commandLine(args), directory = widen(cwd);
    std::wstring block = env.empty() ? std::wstring() : environmentBlock(env);
    const DWORD flags = CREATE_NO_WINDOW | (scoped ? EXTENDED_STARTUPINFO_PRESENT : 0) |
                        (block.empty() ? 0 : CREATE_UNICODE_ENVIRONMENT);
    const BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, flags,
                                   block.empty() ? nullptr : block.data(),
                                   directory.empty() ? nullptr : directory.c_str(),
                                   scoped ? (LPSTARTUPINFOW)&si : &si.StartupInfo, &pi);
    if (attributes) DeleteProcThreadAttributeList(attributes);
    CloseHandle(writeEnd);
    if (!ok) {
        const DWORD code = GetLastError();
        CloseHandle(readEnd);
        if (job) CloseHandle(job);
        result.error = "cannot start '" + args[0] + "' (Windows error " + std::to_string(code) + ")";
        return result;
    }
    if (job && !AssignProcessToJobObject(job, pi.hProcess)) { CloseHandle(job); job = nullptr; }
    CloseHandle(pi.hThread);
    result.started = true;

    std::thread reader([sink, readEnd, reading] {
        char buffer[8192];
        DWORD got = 0;
        while (ReadFile(readEnd, buffer, sizeof buffer, &got, nullptr) && got) (*sink)(buffer, got);
        CloseHandle(readEnd);
        reading->store(false);
    });

    for (;;) {
        if (WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0) break;
        if (!stopRequested()) continue;
        if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        result.killed = true;
        break;
    }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    result.exitCode = (int)code;
    CloseHandle(pi.hProcess);
    if (job) CloseHandle(job);
#else
    int fds[2];
    if (pipe(fds) != 0) { result.error = "cannot create a pipe"; return result; }
    std::vector<char*> argv;
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        result.error = "cannot fork";
        return result;
    }
    if (pid == 0) {
        setpgid(0, 0);                                   // its own group: a stop kills the whole tree
        if (!cwd.empty() && chdir(cwd.c_str()) != 0) _exit(127);
        for (const auto& [key, value] : env) setenv(key.c_str(), value.c_str(), 1);
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        if (const int null = open("/dev/null", O_RDONLY); null >= 0) { dup2(null, STDIN_FILENO); close(null); }
        close(fds[0]);
        close(fds[1]);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(fds[1]);
    setpgid(pid, pid);                                   // here too, so the signal cannot race the child's own call
    result.started = true;

    const int readEnd = fds[0];
    std::thread reader([sink, readEnd, reading] {
        char buffer[8192];
        for (ssize_t n; (n = read(readEnd, buffer, sizeof buffer)) > 0 || (n < 0 && errno == EINTR);)
            if (n > 0) (*sink)(buffer, (size_t)n);
        close(readEnd);
        reading->store(false);
    });

    int status = 0;
    for (;;) {
        const pid_t done = waitpid(pid, &status, WNOHANG);
        if (done == pid || (done < 0 && errno != EINTR)) break;
        if (!stopRequested()) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); continue; }
        kill(-pid, SIGKILL);
        waitpid(pid, &status, 0);
        result.killed = true;
        break;
    }
    result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1;
#endif

    // The reader ends when every writer has closed the pipe. Usually that is now; give a
    // stray grandchild a few seconds, then let the thread finish on its own.
    for (int i = 0; i < 50 && reading->load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (reading->load()) reader.detach(); else reader.join();
    return result;
}

} // namespace srv
