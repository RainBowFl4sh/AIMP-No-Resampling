// Linux (2.9.0): what is behind AIMP - the facts the plugin and the audio chain need.
//
//   * AIMP for Linux plays through ALSA (its BASS library). Its output list shows ALSA devices: "Default",
//     "PipeWire Sound Server", "PulseAudio Sound Server" or a sound card directly ("hw:" = no conversion at all).
//     BASS tells which ALSA device a name stands for.
//   * PipeWire (the sound server of current distributions): pw-dump shows AIMP's stream, the device it plays
//     into, the rates that device offers and the volumes; pw-metadata the rate the plugin forces.
//   * PulseAudio without PipeWire (older systems): pactl info.
//   * The sound card itself: /proc/asound/card*/pcm*p/sub*/hw_params is the rate the hardware really runs at,
//     whoever opened it - and "owner_pid" in the status file tells whether AIMP opened it directly.
// Nothing here needs a library: the tools are run as programs and the kernel files are read.
#pragma once
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <condition_variable>
#include <cmath>
#include <mutex>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "../Common.h"
#include "../Config.h"
#include "../Json.h"

extern char** environ;

namespace ar {
namespace lnx {

inline bool InPath(const char* exe) {
    const char* path = getenv("PATH");
    std::string p = path ? path : "/usr/local/bin:/usr/bin:/bin";
    size_t start = 0;
    while (start <= p.size()) {
        size_t end = p.find(':', start);
        if (end == std::string::npos) end = p.size();
        std::string full = p.substr(start, end - start) + "/" + exe;
        if (access(full.c_str(), X_OK) == 0) return true;
        start = end + 1;
    }
    return false;
}

// Runs a program without output; true if it ended with 0
inline bool Run(std::vector<std::string> args) {
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(&a[0]);
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    int rc = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) return false;
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return false;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// Runs a program and collects what it prints; gives up after timeoutMs (the program is ended then)
inline bool Capture(std::vector<std::string> args, std::string& out, int timeoutMs) {
    int fd[2];
    if (pipe(fd) != 0) return false;
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(&a[0]);
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addclose(&fa, fd[1]);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    int rc = posix_spawnp(&pid, argv[0], &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (rc != 0) {
        close(fd[0]);
        return false;
    }
    bool done = false;
    int64_t end = NowMs() + timeoutMs;
    char buf[8192];
    while (!done) {
        int64_t now = NowMs();
        if (now >= end) break;
        pollfd p{fd[0], POLLIN, 0};
        int r = poll(&p, 1, (int)(end - now));
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        ssize_t n = read(fd[0], buf, sizeof(buf));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) done = true;  // end of output: the program has finished
        else if (out.size() < (8u << 20)) out.append(buf, (size_t)n);
    }
    close(fd[0]);
    if (!done) kill(pid, SIGKILL);
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return false;
    return done && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

inline std::string ReadFile(const std::string& path, size_t max = 1 << 16) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::string();
    std::string s;
    char buf[4096];
    while (f && s.size() < max) {
        f.read(buf, sizeof(buf));
        s.append(buf, (size_t)f.gcount());
    }
    return s;
}

// "rate: 96000 (96000/1)" -> value after "key:"
inline std::string Field(const std::string& text, const std::string& key) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        size_t c = line.find(':');
        if (c == std::string::npos || Trim(line.substr(0, c)) != key) continue;
        return Trim(line.substr(c + 1));
    }
    return std::string();
}

// ---------------------------------------------------------------- the sound card (kernel)
struct HwPcm {
    int card = -1, device = -1;
    uint32_t rate = 0;     // what the hardware runs at right now (0 = closed)
    tstring format;        // e.g. S32_LE
    int ownerPid = 0;      // process that opened it
};

// "Name of card 1" from /proc/asound/cards ("1 [KA11 ]: USB-Audio - FiiO KA11")
inline tstring CardName(int card) {
    std::istringstream in(ReadFile("/proc/asound/cards"));
    std::string line;
    while (std::getline(in, line)) {
        std::string t = Trim(line);
        if (t.empty() || !isdigit((unsigned char)t[0]) || atoi(t.c_str()) != card) continue;
        size_t dash = t.find(" - ");
        if (dash != std::string::npos) return Trim(t.substr(dash + 3));
        size_t b = t.find('['), e = t.find(']');
        if (b != std::string::npos && e != std::string::npos && e > b) return Trim(t.substr(b + 1, e - b - 1));
    }
    return std::string();
}

// The playback PCMs that are open right now (one entry per open sub-device)
inline std::vector<HwPcm> OpenPcms() {
    std::vector<HwPcm> r;
    DIR* d = opendir("/proc/asound");
    if (!d) return r;
    std::vector<int> cards;
    while (dirent* e = readdir(d))
        if (!strncmp(e->d_name, "card", 4) && isdigit((unsigned char)e->d_name[4])) cards.push_back(atoi(e->d_name + 4));
    closedir(d);
    for (int c : cards) {
        std::string base = "/proc/asound/card" + std::to_string(c);
        DIR* cd = opendir(base.c_str());
        if (!cd) continue;
        std::vector<std::string> pcms;
        while (dirent* e = readdir(cd)) {
            std::string n = e->d_name;
            if (n.compare(0, 3, "pcm") == 0 && n.size() > 4 && n.back() == 'p') pcms.push_back(n);
        }
        closedir(cd);
        for (auto& p : pcms) {
            std::string dir = base + "/" + p;
            DIR* pd = opendir(dir.c_str());
            if (!pd) continue;
            std::vector<std::string> subs;
            while (dirent* e = readdir(pd))
                if (!strncmp(e->d_name, "sub", 3)) subs.push_back(e->d_name);
            closedir(pd);
            for (auto& s : subs) {
                std::string hw = ReadFile(dir + "/" + s + "/hw_params");
                if (hw.empty() || hw.compare(0, 6, "closed") == 0) continue;
                HwPcm x;
                x.card = c;
                x.device = atoi(p.c_str() + 3);
                std::string rate = Field(hw, "rate");
                x.rate = (uint32_t)strtoul(rate.c_str(), nullptr, 10);
                x.format = Field(hw, "format");
                x.ownerPid = atoi(Field(ReadFile(dir + "/" + s + "/status"), "owner_pid").c_str());
                if (x.rate) r.push_back(x);
            }
        }
    }
    return r;
}

// Rates a USB sound card offers ("Rates: 44100, 48000, 96000" in /proc/asound/cardN/stream0); empty = not known
inline std::vector<uint32_t> UsbRates(int card) {
    std::vector<uint32_t> r;
    std::istringstream in(ReadFile("/proc/asound/card" + std::to_string(card) + "/stream0"));
    std::string line;
    bool playback = false;
    while (std::getline(in, line)) {
        std::string t = Trim(line);
        if (t.compare(0, 8, "Playback") == 0) playback = true;
        else if (t.compare(0, 7, "Capture") == 0) playback = false;
        if (!playback || t.compare(0, 6, "Rates:") != 0) continue;
        for (auto& v : Split(t.substr(6), ','))
            if (uint32_t hz = (uint32_t)strtoul(Trim(v).c_str(), nullptr, 10))
                if (std::find(r.begin(), r.end(), hz) == r.end()) r.push_back(hz);
    }
    return r;
}

// ---------------------------------------------------------------- AIMP's ALSA device (BASS)
// AIMP's output name ("ALSA: PipeWire Sound Server") -> the ALSA device BASS opens ("pipewire", "hw:CARD=X,DEV=0")
inline tstring AlsaDeviceOf(const tstring& aimpOutput) {
    struct Info { const char* name; const char* driver; unsigned long flags; };
    typedef int (*GetInfo)(unsigned long, Info*);
    static GetInfo get = (GetInfo)dlsym(RTLD_DEFAULT, "BASS_GetDeviceInfo");
    if (!get) return tstring();
    tstring name = aimpOutput;
    size_t colon = name.find(": ");
    if (colon != tstring::npos && colon < 8) name = name.substr(colon + 2);  // "ALSA: "
    tstring inUse;
    for (unsigned long i = 0; i < 64; i++) {
        Info d{nullptr, nullptr, 0};
        if (!get(i, &d)) break;
        if (!d.name || !d.driver) continue;
        if (Trim(d.name) == Trim(name)) return d.driver;
        if ((d.flags & 4) && inUse.empty()) inUse = d.driver;  // BASS_DEVICE_INIT: the device AIMP has open
    }
    return name.empty() ? inUse : tstring();
}

// ---------------------------------------------------------------- PulseAudio (also pipewire-pulse)
struct Pulse {
    bool running = false, onPipeWire = false;
    uint32_t defaultRate = 0;
    bool avoidResampling = false;  // daemon.conf: avoid-resampling = yes (PulseAudio 11+)
    uint32_t alternateRate = 0;
    tstring defaultSink;

    static Pulse Read() {
        Pulse p;
        std::string out;
        if (!InPath("pactl") || !Capture({"pactl", "info"}, out, 1500)) return p;
        p.running = true;
        std::string server = Field(out, "Server Name");
        p.onPipeWire = server.find("PipeWire") != std::string::npos;
        std::string spec = Field(out, "Default Sample Specification");  // "s16le 2ch 44100Hz"
        size_t hz = spec.rfind("Hz");
        if (hz != std::string::npos) {
            size_t sp = spec.rfind(' ', hz);
            p.defaultRate = (uint32_t)strtoul(spec.c_str() + (sp == std::string::npos ? 0 : sp + 1), nullptr, 10);
        }
        p.defaultSink = Field(out, "Default Sink");
        if (!p.onPipeWire) {  // the user's file wins over the system's
            const char* home = getenv("HOME");
            const char* xdg = getenv("XDG_CONFIG_HOME");
            std::string user = xdg && *xdg ? std::string(xdg) + "/pulse/daemon.conf" : home ? std::string(home) + "/.config/pulse/daemon.conf" : std::string();
            for (const std::string& f : {std::string("/etc/pulse/daemon.conf"), user}) {
                std::istringstream in(ReadFile(f));
                std::string line;
                while (std::getline(in, line)) {
                    std::string t = Trim(line);
                    if (t.empty() || t[0] == ';' || t[0] == '#') continue;
                    size_t eq = t.find('=');
                    if (eq == std::string::npos) continue;
                    std::string k = Trim(t.substr(0, eq)), v = Lower(Trim(t.substr(eq + 1)));
                    if (k == "avoid-resampling") p.avoidResampling = v == "yes" || v == "true" || v == "1" || v == "on";
                    if (k == "alternate-sample-rate") p.alternateRate = (uint32_t)strtoul(v.c_str(), nullptr, 10);
                }
            }
        }
        return p;
    }
};

// ---------------------------------------------------------------- PipeWire
inline bool PipeWireRunning() {
    if (!InPath("pw-metadata")) return false;
    std::string out;
    return Capture({"pw-metadata", "-n", "settings", "0", "clock.rate"}, out, 1500);
}

struct PwState {
    bool ok = false;                 // pw-dump could be read
    uint32_t forced = 0;             // clock.force-rate (0 = PipeWire chooses)
    uint32_t defaultRate = 0;        // clock.rate
    std::vector<uint32_t> allowed;   // clock.allowed-rates
    // AIMP's stream in PipeWire
    bool aimp = false;
    uint32_t aimpRate = 0;
    int aimpVolume = -1;             // % (stream volume in PipeWire), -1 = unknown
    bool aimpMuted = false;
    // the device AIMP plays into (the default output if AIMP's stream is not linked yet)
    tstring sink, sinkName, api;     // description, node name, "alsa" / "bluez5" / ...
    int card = -1, device = -1;
    uint32_t sinkRate = 0;           // format of the device node, if negotiated
    uint32_t sinkMin = 0, sinkMax = 0;
    std::vector<uint32_t> sinkRates; // offered rates if PipeWire lists them
    int sinkVolume = -1;             // % software volume of the device (changes the samples), -1 = unknown
    bool sinkMuted = false;
    // 2.9: virtual devices between AIMP and the device (Pulsemeeter, or routes made by hand, e.g. with qpwgraph).
    // They run in PipeWire's graph like everything else: same rate, nothing resampled - but their volume counts.
    struct Hop {
        tstring name, desc;          // node name, description
        int volume = -1;             // % (changes the samples), -1 = unknown
        bool muted = false;
        int routeVolume = -1;        // Pulsemeeter's per-route volume (pw-loopback) to the next device, -1 = none
        bool pulsemeeter = false;    // a device of Pulsemeeter's config
    };
    std::vector<Hop> via;            // in order: the first is the device AIMP plays into
    int moreOutputs = 0;             // further devices the last virtual device also plays to (A2, A3 ...)
    bool pulsemeeter = false;        // Pulsemeeter is installed / set up (config.json)
    bool pulsemeeterRunning = false; // its devices exist in PipeWire right now

    bool Offers(uint32_t hz) const {
        if (!sinkRates.empty()) return std::find(sinkRates.begin(), sinkRates.end(), hz) != sinkRates.end();
        if (sinkMax) return hz >= sinkMin && hz <= sinkMax;
        return true;  // not known: try
    }

    static uint32_t Num(const Json& j) { return j.type == Json::Number ? (uint32_t)strtoul(j.str.c_str(), nullptr, 10) : 0; }
    static int Percent(const Json& props, const char* key) {
        const Json& v = props[key];
        double m = -1;
        if (v.type == Json::Array) {
            for (auto& x : v.items)
                if (x.type == Json::Number) m = (std::max)(m, atof(x.str.c_str()));
        } else if (v.type == Json::Number) {
            m = atof(v.str.c_str());
        }
        // PipeWire keeps linear factors; desktops (and pactl, Pulsemeeter) show the cubic scale: 0.512 = 80 %
        return m < 0 ? -1 : (int)(std::cbrt(m) * 100 + 0.5);
    }
    static std::string Prop(const Json& props, const char* key) {
        const Json& v = props[key];
        return v.type == Json::String || v.type == Json::Number ? v.str : std::string();
    }

    static PwState Read() {
        PwState s;
        std::string out;
        Json all;
        if (!InPath("pw-dump") || !Capture({"pw-dump"}, out, 3000) || !Json::Parse(out, all) || all.type != Json::Array) return s;
        s.ok = true;
        std::string defSink;
        for (auto& o : all.items) {
            if (o["type"].str != "PipeWire:Interface:Metadata") continue;
            for (auto& m : o["metadata"].items) {
                const std::string& k = m["key"].str;
                const Json& v = m["value"];
                if (k == "clock.force-rate") s.forced = Num(v);
                else if (k == "clock.rate") s.defaultRate = Num(v);
                else if (k == "clock.allowed-rates") {
                    std::string t = v.type == Json::String ? v.str : std::string();
                    for (auto& x : Split(t, ' '))
                        if (uint32_t hz = (uint32_t)strtoul(x.c_str(), nullptr, 10)) s.allowed.push_back(hz);
                } else if (k == "default.audio.sink") {
                    defSink = v["name"].str;
                }
            }
        }
        // AIMP's stream: the playback stream of this process
        std::string pid = std::to_string(getpid());
        int aimpId = -1, sinkId = -1;
        for (auto& o : all.items) {
            if (o["type"].str != "PipeWire:Interface:Node") continue;
            const Json& p = o["info"]["props"];
            if (Prop(p, "media.class") != "Stream/Output/Audio" || Prop(p, "application.process.id") != pid) continue;
            aimpId = atoi(o["id"].str.c_str());
            s.aimp = true;
            for (auto& f : o["info"]["params"]["Format"].items) s.aimpRate = Num(f["rate"]);
            for (auto& pr : o["info"]["params"]["Props"].items) {
                int v = Percent(pr, "channelVolumes");
                if (v >= 0) s.aimpVolume = v;
                if (pr["mute"].str == "true") s.aimpMuted = true;
            }
            break;
        }
        if (aimpId >= 0)
            for (auto& o : all.items)
                if (o["type"].str == "PipeWire:Interface:Link" && atoi(o["info"]["output-node-id"].str.c_str()) == aimpId)
                    sinkId = atoi(o["info"]["input-node-id"].str.c_str());
        std::map<int, const Json*> nodes;
        std::vector<std::pair<int, int>> links;  // output node -> input node
        for (auto& o : all.items) {
            if (o["type"].str == "PipeWire:Interface:Node") nodes[atoi(o["id"].str.c_str())] = &o;
            else if (o["type"].str == "PipeWire:Interface:Link")
                links.push_back({atoi(o["info"]["output-node-id"].str.c_str()), atoi(o["info"]["input-node-id"].str.c_str())});
        }
        // Between two tracks AIMP's stream may not exist yet: it goes where it went before if it was moved to
        // another device than the default one (e.g. into Pulsemeeter with the desktop's sound settings - PipeWire
        // remembers that per program), otherwise to the default output
        static std::mutex lastM;
        static std::string lastSink, lastDefault;
        {
            std::lock_guard<std::mutex> l(lastM);
            if (sinkId >= 0) {
                auto it = nodes.find(sinkId);
                lastSink = it == nodes.end() ? std::string() : Prop((*it->second)["info"]["props"], "node.name");
                lastDefault = defSink;
            }
        }
        std::string want = defSink;
        if (sinkId < 0) {
            std::lock_guard<std::mutex> l(lastM);
            if (!lastSink.empty() && lastSink != lastDefault) want = lastSink;
        }
        if (sinkId < 0) {  // WirePlumber's memory: "Output/Audio:application.name:PipeWire\sALSA\s\oAIMP\c:target=Main"
            const char* st = getenv("XDG_STATE_HOME");
            const char* home = getenv("HOME");
            std::string dir = st && *st ? std::string(st) : std::string(home ? home : "") + "/.local/state";
            std::istringstream in(ReadFile(dir + "/wireplumber/restore-stream", 1 << 20));
            std::string line;
            while (std::getline(in, line)) {
                size_t k = line.find(":target=");
                if (k == std::string::npos || line.compare(0, 13, "Output/Audio:") != 0 || line.find("AIMP") == std::string::npos) continue;
                std::string t = Trim(line.substr(k + 8));
                for (auto& n : nodes)
                    if (!t.empty() && Prop((*n.second)["info"]["props"], "node.name") == t) want = t;
            }
        }
        if (sinkId < 0 && !want.empty())
            for (auto& n : nodes)
                if (Prop((*n.second)["info"]["props"], "node.name") == want) { sinkId = n.first; break; }
        if (sinkId < 0 && want != defSink && !defSink.empty())
            for (auto& n : nodes)
                if (Prop((*n.second)["info"]["props"], "node.name") == defSink) { sinkId = n.first; break; }
        auto props = [&](int id) -> const Json& {
            static const Json none;
            auto it = nodes.find(id);
            return it == nodes.end() ? none : (*it->second)["info"]["props"];
        };
        auto isSink = [&](int id) { return Prop(props(id), "media.class").compare(0, 10, "Audio/Sink") == 0; };
        auto volumeOf = [&](int id, int& vol, bool& muted) {
            auto it = nodes.find(id);
            if (it == nodes.end()) return;
            // a virtual device has no hardware volume: every volume it has changes the samples (the lowest counts)
            for (auto& pr : (*it->second)["info"]["params"]["Props"].items) {
                for (const char* k : {"volume", "channelVolumes", "softVolumes", "monitorVolumes"}) {
                    int v = Percent(pr, k);
                    if (v >= 0 && (vol < 0 || v < vol)) vol = v;
                }
                if (pr["softMute"].str == "true" || pr["mute"].str == "true" || pr["monitorMute"].str == "true") muted = true;
            }
        };
        // Pulsemeeter's devices (its config.json: virtual inputs "vi", virtual outputs "b")
        std::vector<std::string> pmNames;
        {
            const char* home = getenv("HOME");
            const char* xdg = getenv("XDG_CONFIG_HOME");
            std::string dir = xdg && *xdg ? std::string(xdg) : std::string(home ? home : "") + "/.config";
            std::string text = ReadFile(dir + "/pulsemeeter/config.json", 1 << 20);
            Json cfg;
            if (!text.empty() && Json::Parse(text, cfg)) {
                s.pulsemeeter = true;
                for (const char* t : {"vi", "b"})
                    for (auto& d : cfg["devices"][t].fields) pmNames.push_back(d.second["name"].str);
            }
            if (!s.pulsemeeter) s.pulsemeeter = InPath("pulsemeeter");
        }
        auto isPm = [&](const std::string& name) { return std::find(pmNames.begin(), pmNames.end(), name) != pmNames.end(); };
        for (auto& n : nodes)
            if (isPm(Prop((*n.second)["info"]["props"], "node.name"))) s.pulsemeeterRunning = true;
        // the devices a virtual device plays to: directly, or through a pw-loopback (Pulsemeeter's per-route volume)
        auto targets = [&](int id, std::vector<std::pair<int, int>>& out) {  // device, route volume
            for (auto& l : links) {
                if (l.first != id) continue;
                int t = l.second;
                int route = -1;
                if (!isSink(t)) {
                    std::string group = Prop(props(t), "node.group");
                    if (group.empty() || Prop(props(t), "media.class") != "Stream/Input/Audio") continue;
                    int play = -1;
                    for (auto& n : nodes)
                        if (n.first != t && Prop((*n.second)["info"]["props"], "node.group") == group &&
                            Prop((*n.second)["info"]["props"], "media.class") == "Stream/Output/Audio") play = n.first;
                    if (play < 0) continue;
                    bool m = false;
                    volumeOf(play, route, m);
                    if (m) route = 0;
                    t = -1;
                    for (auto& l2 : links)
                        if (l2.first == play && isSink(l2.second)) { t = l2.second; break; }
                    if (t < 0) continue;
                }
                bool dup = false;
                for (auto& x : out) dup |= x.first == t;
                if (!dup) out.push_back({t, route});
            }
        };
        int cur = sinkId;
        std::vector<int> seen;
        for (int hop = 0; cur >= 0 && hop < 6; hop++) {
            seen.push_back(cur);
            const Json& p = props(cur);
            if (!Prop(p, "device.api").empty()) break;  // a real device (ALSA, Bluetooth ...)
            std::vector<std::pair<int, int>> t;
            targets(cur, t);
            for (size_t k = 0; k < t.size(); k++)
                if (std::find(seen.begin(), seen.end(), t[k].first) != seen.end()) t.erase(t.begin() + (long)k--);
            if (t.empty()) break;  // nothing behind it: this is the device (or a virtual device without output)
            Hop h;
            h.name = Prop(p, "node.name");
            h.desc = Prop(p, "node.description");
            if (h.desc.empty()) h.desc = h.name;
            h.pulsemeeter = isPm(h.name);
            volumeOf(cur, h.volume, h.muted);
            // the next one: a real device first (A1 before a virtual output)
            size_t pick = 0;
            for (size_t k = 0; k < t.size(); k++)
                if (!Prop(props(t[k].first), "device.api").empty()) { pick = k; break; }
            h.routeVolume = t[pick].second;
            s.via.push_back(h);
            s.moreOutputs = (int)t.size() - 1;
            cur = t[pick].first;
        }
        if (cur >= 0 && nodes.count(cur)) {
            const Json& o = *nodes[cur];
            const Json& p = o["info"]["props"];
            s.sinkName = Prop(p, "node.name");
            s.sink = Prop(p, "node.description");
            if (s.sink.empty()) s.sink = Prop(p, "node.nick");
            if (s.sink.empty()) s.sink = s.sinkName;
            s.api = Prop(p, "device.api");
            std::string card = Prop(p, "api.alsa.card");
            if (card.empty()) card = Prop(p, "alsa.card");
            if (!card.empty()) s.card = atoi(card.c_str());
            std::string dev = Prop(p, "api.alsa.pcm.device");
            if (dev.empty()) dev = Prop(p, "alsa.device");
            s.device = dev.empty() ? (s.card >= 0 ? 0 : -1) : atoi(dev.c_str());
            for (auto& f : o["info"]["params"]["Format"].items) s.sinkRate = Num(f["rate"]);
            for (auto& f : o["info"]["params"]["EnumFormat"].items) {
                const Json& r = f["rate"];
                if (r.type == Json::Number) s.sinkRates.push_back(Num(r));
                else if (r.type == Json::Object) {
                    if (r["min"].type == Json::Number) { s.sinkMin = Num(r["min"]); s.sinkMax = Num(r["max"]); }
                    for (auto& kv : r.fields)
                        if (kv.first.compare(0, 3, "alt") == 0 && kv.second.type == Json::Number) s.sinkRates.push_back(Num(kv.second));
                }
            }
            if (s.sinkMax > 1000000) s.sinkMin = s.sinkMax = 0;  // "any rate" (virtual devices)
            for (auto& pr : o["info"]["params"]["Props"].items) {
                int v = Percent(pr, "softVolumes");
                if (v >= 0) s.sinkVolume = v;
                if (pr["softMute"].str == "true" || pr["mute"].str == "true") s.sinkMuted = true;
            }
        }
        return s;
    }
};

}  // namespace lnx
}  // namespace ar

namespace ar {
namespace lnx {

// "hw:CARD=Device,DEV=0", "hw:1,0", "plughw:Device" -> the card's number (-1 = not a single card)
inline int CardIndex(const tstring& alsaDevice) {
    size_t colon = alsaDevice.find(':');
    if (colon == tstring::npos) return -1;
    std::string rest = alsaDevice.substr(colon + 1);
    size_t c = rest.find("CARD=");
    std::string id = c != std::string::npos ? rest.substr(c + 5) : rest;
    size_t comma = id.find(',');
    if (comma != std::string::npos) id = id.substr(0, comma);
    id = Trim(id);
    if (id.empty()) return -1;
    if (std::all_of(id.begin(), id.end(), [](char ch) { return isdigit((unsigned char)ch); })) return atoi(id.c_str());
    std::istringstream in(ReadFile("/proc/asound/cards"));
    std::string line;
    while (std::getline(in, line)) {  // " 1 [Device         ]: USB-Audio - USB Audio DAC"
        std::string t = Trim(line);
        size_t b = t.find('['), e = t.find(']');
        if (t.empty() || !isdigit((unsigned char)t[0]) || b == std::string::npos || e == std::string::npos || e < b) continue;
        if (Trim(t.substr(b + 1, e - b - 1)) == id) return atoi(t.c_str());
    }
    return -1;
}

// ALSA devices that are a sound card itself (no sound server in between)
inline bool IsCardDevice(const tstring& dev) {
    static const char* direct[] = {"hw:", "plughw:", "front:", "surround", "iec958:", "hdmi:", "sysdefault:", "dmix:", "usbstream:"};
    for (const char* p : direct)
        if (dev.compare(0, strlen(p), p) == 0) return true;
    return false;
}

// Output type for "Automatic": what AIMP's output device really is. Cached for 2 s (it runs tools).
inline OutputMode DetectMode(const tstring& aimpOutput) {
    static std::mutex m;
    static tstring lastName;
    static OutputMode lastMode = OutputMode::Direct;
    static int64_t lastAt = 0;
    {
        std::lock_guard<std::mutex> l(m);
        if (lastAt && aimpOutput == lastName && NowMs() - lastAt < 2000) return lastMode;
    }
    OutputMode mode;
    tstring dev = AlsaDeviceOf(aimpOutput);
    bool ownCard = false;
    for (auto& p : OpenPcms())
        if (p.ownerPid == (int)getpid()) ownCard = true;  // AIMP holds a sound card itself
    if (ownCard || IsCardDevice(dev)) mode = OutputMode::Direct;
    else if (PipeWireRunning()) mode = OutputMode::PipeWire;
    else if (Pulse::Read().running) mode = OutputMode::PulseAudio;
    else mode = OutputMode::Direct;  // ALSA "default" without a sound server: the first sound card
    std::lock_guard<std::mutex> l(m);
    lastName = aimpOutput;
    lastMode = mode;
    lastAt = NowMs();
    return mode;
}

// PipeWire's default output (node name), "" = not known. Cheap enough to be asked every few seconds.
inline tstring DefaultSinkName() {
    std::string out;
    if (!Capture({"pw-metadata", "-n", "default", "0", "default.audio.sink"}, out, 1500)) return tstring();
    size_t k = out.find("\"name\"");
    if (k == std::string::npos) return tstring();
    size_t a = out.find('"', out.find(':', k) + 1);
    size_t b = a == std::string::npos ? a : out.find('"', a + 1);
    return a == std::string::npos || b == std::string::npos ? tstring() : out.substr(a + 1, b - a - 1);
}

// ---------------------------------------------------------------- facts for the audio chain window
// The chain refreshes every 2 s on AIMP's main thread; the tools take some 10-100 ms, so the facts are collected
// on a thread of their own and the window shows the last result (the first time it waits for it).
struct Facts {
    tstring aimpOutput, alsaDevice;
    OutputMode mode = OutputMode::Direct;
    PwState pw;
    Pulse pulse;
    bool pulseRead = false;
    std::vector<HwPcm> pcms;   // open playback PCMs (kernel)
    int card = -1;             // the card AIMP's sound ends up at, if known
    tstring cardName;
    HwPcm hw;                  // what that card really runs at (rate 0 = closed / not known)
    bool aimpOwnsCard = false; // AIMP opened the card itself (ALSA direct)
};

class FactsCache {
    std::mutex m_;
    std::condition_variable cv_;
    std::thread t_;
    bool busy_ = false, quit_ = false;
    tstring want_;
    Facts last_;
    bool have_ = false;
    int64_t at_ = 0;

    static Facts Collect(const tstring& aimpOutput) {
        Facts f;
        f.aimpOutput = aimpOutput;
        f.alsaDevice = AlsaDeviceOf(aimpOutput);
        f.mode = DetectMode(aimpOutput);
        f.pcms = OpenPcms();
        for (auto& p : f.pcms)
            if (p.ownerPid == (int)getpid()) { f.aimpOwnsCard = true; f.card = p.card; f.hw = p; }
        if (f.mode == OutputMode::PipeWire) {
            f.pw = PwState::Read();
            if (f.card < 0) f.card = f.pw.card;
        } else if (f.mode == OutputMode::PulseAudio) {
            f.pulse = Pulse::Read();
            f.pulseRead = true;
        }
        if (f.card < 0) f.card = CardIndex(f.alsaDevice);
        if (f.card >= 0) {
            f.cardName = CardName(f.card);
            if (!f.hw.rate)
                for (auto& p : f.pcms)
                    if (p.card == f.card && p.rate && (f.pw.device < 0 || p.device == f.pw.device)) f.hw = p;
        }
        return f;
    }

public:
    static FactsCache& Get() {
        static FactsCache c;
        return c;
    }

    // Main thread: the latest facts for AIMP's output (fresh up to ~2 s)
    Facts Latest(const tstring& aimpOutput) {
        std::unique_lock<std::mutex> l(m_);
        if (!t_.joinable() && !quit_)
            t_ = std::thread([this] {
                std::unique_lock<std::mutex> lk(m_);
                for (;;) {
                    cv_.wait(lk, [this] { return quit_ || busy_; });
                    if (quit_) return;
                    tstring out = want_;
                    lk.unlock();
                    Facts f = Collect(out);
                    lk.lock();
                    last_ = f;
                    have_ = true;
                    at_ = NowMs();
                    busy_ = false;
                    cv_.notify_all();
                }
            });
        bool fresh = have_ && last_.aimpOutput == aimpOutput && NowMs() - at_ < 1500;
        if (!fresh && !busy_) {
            want_ = aimpOutput;
            busy_ = true;
            cv_.notify_all();
        }
        if (!have_ || last_.aimpOutput != aimpOutput)  // nothing to show yet: wait for it (at most 3 s)
            cv_.wait_for(l, std::chrono::milliseconds(3000), [&] { return quit_ || (!busy_ && have_); });
        return last_;
    }

    // Finalize: the thread must end before the plugin is unloaded
    void Stop() {
        {
            std::lock_guard<std::mutex> l(m_);
            quit_ = true;
            cv_.notify_all();
        }
        if (t_.joinable()) t_.join();
        std::lock_guard<std::mutex> l(m_);
        quit_ = false;  // AIMP may load the plugin again without unloading it
        have_ = false;
    }
};

}  // namespace lnx
}  // namespace ar
