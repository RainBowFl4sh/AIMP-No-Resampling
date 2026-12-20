// 2.9.0: the legacy method on Linux (ASIO / Exclusive tab on Windows, "AIMP rate" tab on Linux): AIMP is closed
// and started again with the new rate in AIMP.ini - the counterpart of win/Restart.h without the still image.
//
// AIMP writes AIMP.ini itself when it closes, so the new values can only be written after that. A child process
// of AIMP (fork) waits for AIMP to end, writes the values and starts AIMP again. The child never runs code that
// could wait for a lock held by another AIMP thread at the moment of the fork: no logger, no stdio, no time zone
// functions - only plain system calls and memory (glibc keeps malloc usable after fork).
#pragma once
#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <climits>
#include <string>
#include <vector>

#include "../BitPerfect.h"

namespace ar {
namespace lnx {

// AIMP.ini of AIMP for Linux is UTF-16 LE with CRLF (like on Windows); UTF-8 with or without BOM is handled too.
// Sets [section] key=value; encoding, BOM and line endings stay as they are. Keys are compared without case.
inline std::string PatchIniText(const std::string& raw, const std::string& section, const std::string& key,
                                const std::string& value) {
    bool u16 = raw.size() >= 2 && (unsigned char)raw[0] == 0xFF && (unsigned char)raw[1] == 0xFE;
    std::u16string text;
    if (u16) {
        for (size_t i = 2; i + 1 < raw.size(); i += 2)
            text += (char16_t)((unsigned char)raw[i] | ((unsigned char)raw[i + 1] << 8));
    } else {
        for (char c : raw) text += (char16_t)(unsigned char)c;  // bytes kept as they are (UTF-8 stays UTF-8)
    }
    auto lower = [](std::u16string s) {
        for (auto& c : s)
            if (c >= u'A' && c <= u'Z') c = (char16_t)(c - u'A' + u'a');
        return s;
    };
    auto trim = [](const std::u16string& s) {
        size_t a = 0, b = s.size();
        while (a < b && (s[a] == u' ' || s[a] == u'\t' || s[a] == 0xFEFF || s[a] == 0xEF || s[a] == 0xBB || s[a] == 0xBF)) a++;
        while (b > a && (s[b - 1] == u' ' || s[b - 1] == u'\t')) b--;
        return s.substr(a, b - a);
    };
    auto wide = [](const std::string& s) {
        std::u16string r;
        for (char c : s) r += (char16_t)(unsigned char)c;  // ASCII only (section, key, number)
        return r;
    };
    std::u16string nl = text.find(u"\r\n") != std::u16string::npos ? u"\r\n" : u"\n";
    std::vector<std::u16string> lines;
    for (size_t pos = 0; pos <= text.size();) {
        size_t e = text.find(u'\n', pos);
        std::u16string line = text.substr(pos, e == std::u16string::npos ? std::u16string::npos : e - pos);
        if (!line.empty() && line.back() == u'\r') line.pop_back();
        lines.push_back(line);
        if (e == std::u16string::npos) break;
        pos = e + 1;
    }
    std::u16string header = u"[" + lower(wide(section)) + u"]", keyEq = lower(wide(key)) + u"=";
    int secLine = -1, keyLine = -1, secEnd = (int)lines.size();
    for (int i = 0; i < (int)lines.size(); i++) {
        std::u16string t = lower(trim(lines[i]));
        if (!t.empty() && t[0] == u'[') {
            if (secLine >= 0) { secEnd = i; break; }
            if (t == header) secLine = i;
        } else if (secLine >= 0 && keyLine < 0) {
            std::u16string compact;
            for (char16_t c : t)
                if (c != u' ' && c != u'\t') compact += c;
            if (compact.compare(0, keyEq.size(), keyEq) == 0) keyLine = i;
        }
    }
    std::u16string entry = wide(key) + u"=" + wide(value);
    if (keyLine >= 0) {
        lines[keyLine] = entry;
    } else if (secLine >= 0) {
        int at = secEnd;  // after the last non-empty line of the section
        while (at - 1 > secLine && trim(lines[at - 1]).empty()) at--;
        lines.insert(lines.begin() + at, entry);
    } else {
        if (!lines.empty() && lines.back().empty()) lines.pop_back();
        lines.push_back(u"[" + wide(section) + u"]");
        lines.push_back(entry);
        lines.push_back(u"");
    }
    std::u16string out;
    for (size_t i = 0; i < lines.size(); i++) out += lines[i] + (i + 1 < lines.size() ? nl : u"");
    std::string bytes;
    if (u16) {
        bytes = "\xFF\xFE";
        for (char16_t c : out) {
            bytes += (char)(c & 0xFF);
            bytes += (char)(c >> 8);
        }
    } else {
        for (char16_t c : out) bytes += (char)(c & 0xFF);
    }
    return bytes;
}

namespace restart_detail {

inline void WriteAll(int fd, const std::string& s) {
    size_t done = 0;
    while (done < s.size()) {
        ssize_t n = write(fd, s.data() + done, s.size() - done);
        if (n <= 0) return;
        done += (size_t)n;
    }
}

// The helper's own log line (no Logger: its lock may have been held by another thread at the fork)
inline void ChildLog(const std::string& path, long utcOffset, const std::string& msg) {
    if (path.empty()) return;
    int fd = open(path.c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return;
    timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    long long s = (long long)ts.tv_sec + utcOffset;
    long d = (long)(s % 86400);
    if (d < 0) d += 86400;
    char buf[32];
    int h = (int)(d / 3600), m = (int)(d / 60 % 60), sec = (int)(d % 60), ms = (int)(ts.tv_nsec / 1000000);
    std::string t;
    auto two = [&t](int v) { t += (char)('0' + v / 10); t += (char)('0' + v % 10); };
    two(h); t += ':'; two(m); t += ':'; two(sec); t += '.';
    t += (char)('0' + ms / 100); t += (char)('0' + ms / 10 % 10); t += (char)('0' + ms % 10);
    (void)buf;
    WriteAll(fd, t + "  " + msg + "\n");
    close(fd);
}

inline bool ReadAll(const std::string& path, std::string& out) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char b[8192];
    for (;;) {
        ssize_t n = read(fd, b, sizeof(b));
        if (n < 0) { close(fd); return false; }
        if (n == 0) break;
        out.append(b, (size_t)n);
        if (out.size() > (16u << 20)) { close(fd); return false; }
    }
    close(fd);
    return true;
}

inline bool PatchFile(const std::string& ini, const std::string& section, const std::string& key, const std::string& value) {
    std::string raw;
    if (!ReadAll(ini, raw)) return false;
    std::string bytes = PatchIniText(raw, section, key, value);
    std::string tmp = ini + ".prtmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    WriteAll(fd, bytes);
    bool ok = fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    if (!ok || rename(tmp.c_str(), ini.c_str()) != 0) {
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

inline void SleepMsRaw(long ms) {
    timespec t{ms / 1000, (ms % 1000) * 1000000L};
    while (nanosleep(&t, &t) != 0) {}
}

}  // namespace restart_detail

// AIMP's program file (the .deb starts /opt/aimp/AIMP)
inline std::string AimpExe() {
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return std::string();
    buf[n] = 0;
    std::string s = buf;
    const char* del = " (deleted)";  // AIMP was updated while it runs: the new file has the same name
    if (s.size() > 10 && s.compare(s.size() - 10, 10, del) == 0) s.resize(s.size() - 10);
    return s;
}

// hz = 0: the rate stays; patches: further AIMP.ini values for the bit-perfect mode (BpPatchText);
// startAgain = false: only write the values once AIMP has closed (PatchAimpIniAtExit)
inline bool LaunchRestartHelper(uint32_t hz, const std::string& ini, const std::string& keyPath, const std::string& patchText,
                                bool startAgain) {
    std::vector<std::pair<std::string, std::string>> patches;  // "Section\Key", value
    if (hz && !keyPath.empty()) patches.push_back({keyPath, std::to_string(hz)});
    for (size_t a = 0; a < patchText.size();) {
        size_t b = patchText.find(';', a);
        if (b == std::string::npos) b = patchText.size();
        std::string item = patchText.substr(a, b - a);
        size_t eq = item.find('=');
        if (eq != std::string::npos && BpAllowedPatch(item.substr(0, eq), item.substr(eq + 1)))
            patches.push_back({item.substr(0, eq), item.substr(eq + 1)});
        a = b + 1;
    }
    std::string exe = startAgain ? AimpExe() : std::string();
    if (startAgain && exe.empty()) {
        Log("Restart helper: AIMP's program file not found (/proc/self/exe)");
        return false;
    }
    if (patches.empty() && !startAgain) return true;
    // Everything the child needs is prepared here
    std::string log;
    size_t slash = ini.find_last_of('/');
    if (slash != std::string::npos) log = ini.substr(0, slash + 1) + "PreventResampling.log";
    time_t now = time(nullptr);
    struct tm lt{};
    localtime_r(&now, &lt);
    long off = lt.tm_gmtoff;
    std::vector<std::string> sec, key, val;
    for (auto& p : patches) {
        size_t sep = p.first.find_last_of('\\');
        sec.push_back(sep == std::string::npos ? std::string("AIMPSoundOut") : p.first.substr(0, sep));
        key.push_back(sep == std::string::npos ? p.first : p.first.substr(sep + 1));
        val.push_back(p.second);
    }
    std::vector<std::string> logLines(patches.size());
    for (size_t i = 0; i < patches.size(); i++) logLines[i] = "Restart helper: " + patches[i].first + " = " + val[i];
    std::vector<char*> argv{&exe[0], nullptr};
    pid_t parent = getpid();

    pid_t pid = fork();
    if (pid < 0) {
        Log("Restart helper could not be started (fork)");
        return false;
    }
    if (pid > 0) return true;

    // ---- child
    using namespace restart_detail;
    setsid();
#ifdef SYS_close_range
    if (syscall(SYS_close_range, 3u, ~0u, 0u) != 0)
#endif
        for (int fd = 3; fd < 4096; fd++) close(fd);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);  // the new AIMP must not inherit the thread's blocked signals
    signal(SIGPIPE, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
    bool exited = false;
    for (int i = 0; i < 1000 && !exited; i++) {  // 30 s
        exited = getppid() != parent;
        if (!exited) SleepMsRaw(30);
    }
    if (!exited) {
        ChildLog(log, off, "Restart helper: AIMP did not close - cancelled");
        _exit(1);
    }
    SleepMsRaw(150);
    for (size_t i = 0; i < sec.size(); i++) {
        bool ok = false;
        for (int t = 0; t < 20 && !ok; t++) {
            ok = PatchFile(ini, sec[i], key[i], val[i]);
            if (!ok) SleepMsRaw(150);
        }
        ChildLog(log, off, logLines[i] + (ok ? "" : "  (could NOT write AIMP.ini)"));
    }
    if (!startAgain) _exit(0);
    ChildLog(log, off, "Restart helper: starting AIMP");
    execv(exe.c_str(), argv.data());
    ChildLog(log, off, "Restart helper: could not start AIMP");
    _exit(127);
}

}  // namespace lnx
}  // namespace ar
