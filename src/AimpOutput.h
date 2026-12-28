// AIMP's own output sample rate (main thread only).
//
// AIMP always plays with AIMPSoundOut\DeviceFreq and resamples everything to it. AIMP reads the
// value only at start-up or from its own settings page - there is no plugin interface to change it
// at runtime. If enabled, AIMP is therefore restarted with the new rate (win/Restart.h) and the
// track continues at the same position.
#pragma once
#include <ctime>

#include "AimpUtil.h"
#include "Ini.h"
#include "apiPlayer.h"

namespace ar {

// Sentinel for AIMP 6.00 RC 2+ (build >= 3100) "Auto *" sample rate (AIMPSoundOut\DeviceFreq = 0).
// Distinct from 0 ("unknown") and any real sample rate (>= 4000 Hz).
static constexpr uint32_t kAimpAutoRate = 1;
// AIMP 6.00 RC 2 (SDK build 3100): active output parameters as IAIMPString (e.g. "48000 Hz / 32 Bit (Float) / Stereo")
static constexpr int kAimpPropIdOutputMode = 31;

inline bool IsAudioRate(long v) {
    switch (v) {
        case 22050: case 32000: case 44100: case 48000: case 88200: case 96000:
        case 176400: case 192000: case 352800: case 384000: return true;
    }
    return false;
}

inline tstring AimpRateLabel(uint32_t rate, uint32_t actual = 0) {
    if (rate == kAimpAutoRate)
        return actual >= 4000 ? (tstring(AR_T("Auto (")) + Khz(actual) + AR_T(")")) : tstring(AR_T("Auto"));
    return rate ? Khz(rate) : tstring(AR_T("?"));
}

struct AimpVersionInfo {
    int version = 0;  // e.g. 4070 (4.70), 5400 (5.40), 6000 (6.00)
    int build = 0;    // e.g. 2731, 3097, 3103
    // AIMP 6.00 RC 2 (build >= 3100) added the "Auto *" sample rate option for exclusive / direct outputs.
    // AIMP 4, AIMP 5 and AIMP 6 Beta 1-8 do not have it.
    bool SupportsAutoRate() const { return version >= 6000 && build >= 3100; }
};

inline AimpVersionInfo QueryAimpVersion() {
    AimpVersionInfo info;
    auto vi = Service<IAIMPServiceVersionInfo>(IID_IAIMPServiceVersionInfo);
    if (!vi) return info;
    info.version = vi->GetVersionID();
    info.build = vi->GetBuildNumber();
    return info;
}

// Extracts the sample rate from AIMP_PLAYER_PROPID_OUTPUT_MODE (e.g. "48000 Hz / 32 Bit (Float) / Stereo" -> 48000)
inline uint32_t ParseOutputModeRate(const tstring& s) {
    uint32_t v = 0;
    int digits = 0;
    bool started = false;
    for (size_t i = 0; i < s.size(); i++) {
        TChar c = s[i];
        if (c >= AR_T('0') && c <= AR_T('9')) {
            v = v * 10 + (uint32_t)(c - AR_T('0'));
            digits++;
            started = true;
            if (digits > 7) { v = 0; digits = 0; started = false; }
        } else if (started && (c == AR_T(' ') || c == AR_T('.') || c == AR_T(',') || c == AR_T('\''))) {
            // Only treat as thousands separator if immediately followed by a digit
            if (i + 1 < s.size() && s[i + 1] >= AR_T('0') && s[i + 1] <= AR_T('9')) continue;
            if (digits >= 4 && v >= 4000 && v <= 1536000) return v;
            v = 0; digits = 0; started = false;
        } else if (started) {
            if (digits >= 4 && v >= 4000 && v <= 1536000) return v;
            v = 0; digits = 0; started = false;
        }
    }
    return digits >= 4 && v >= 4000 && v <= 1536000 ? v : 0;
}

// Main thread. Returns the actual running output sample rate reported by AIMP 6.00 RC 2+ (0 on older AIMPs or when idle).
inline uint32_t ActualAimpOutputRate(IAIMPServicePlayer* player) {
    if (!player) return 0;
    Ptr<IAIMPPropertyList> pl;
    Ptr<IAIMPString> s;
    if (Failed(player->QueryInterface(IID_IAIMPPropertyList, pl.OutV())) || !pl) return 0;
    if (Failed(pl->GetValueAsObject(kAimpPropIdOutputMode, IID_IAIMPString, s.OutV())) || !s) return 0;
    return ParseOutputModeRate(FromString(s.Get()));
}

struct IniRateKey {
    tstring path;   // "Section\Key" for IAIMPServiceConfig
    long value = 0; // value in the file (0 = "Auto *" in AIMP 6.00 RC 2+)
};

// Reads AIMP.ini (UTF-8 or UTF-16) and returns keys that look like the output sample rate.
// AIMPSoundOut\DeviceFreq (AIMP 5/6) comes first (including value 0 = "Auto *" in AIMP 6.00 RC 2+).
inline std::vector<IniRateKey> FindAimpRateKeys(const tstring& profileDir) {
    std::vector<IniRateKey> r;
    tstring path = profileDir + AR_T("AIMP.ini");
#ifdef _WIN32
    FILE* f = _wfopen(path.c_str(), L"rb");
#else
    FILE* f = fopen(path.c_str(), "rb");
#endif
    if (!f) return r;
    std::string raw;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && raw.size() < 8 * 1024 * 1024) raw.append(buf, n);
    fclose(f);

    tstring text;
    if (raw.size() >= 2 && (unsigned char)raw[0] == 0xFF && (unsigned char)raw[1] == 0xFE) {
        for (size_t i = 2; i + 1 < raw.size(); i += 2) {  // UTF-16 LE (only BMP/ASCII matters)
            wchar_t c = (wchar_t)((unsigned char)raw[i] | ((unsigned char)raw[i + 1] << 8));
#ifdef _WIN32
            text += c;
#else
            text += (c < 128) ? (char)c : '?';
#endif
        }
    } else {
        size_t start = raw.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
#ifdef _WIN32
        int len = MultiByteToWideChar(CP_UTF8, 0, raw.data() + start, (int)(raw.size() - start), nullptr, 0);
        text.resize(len);
        MultiByteToWideChar(CP_UTF8, 0, raw.data() + start, (int)(raw.size() - start), &text[0], len);
#else
        text = raw.substr(start);
#endif
    }

    tstring section;
    for (auto& line0 : Split(text, AR_T('\n'))) {
        tstring line = Trim(line0);
        if (line.empty() || line[0] == AR_T(';')) continue;
        if (line[0] == AR_T('[') && line.back() == AR_T(']')) { section = line.substr(1, line.size() - 2); continue; }
        size_t eq = line.find(AR_T('='));
        if (eq == tstring::npos) continue;
        tstring key = Trim(line.substr(0, eq)), val = Trim(line.substr(eq + 1));
        if (val.empty() || val.size() > 7) continue;
        long v = 0;
        bool digits = true;
        for (TChar c : val) {
            if (c < AR_T('0') || c > AR_T('9')) { digits = false; break; }
            v = v * 10 + (c - AR_T('0'));
        }
        tstring where = section + AR_T("\\") + key;
        bool isDeviceFreq = EqualsI(where, AR_T("AIMPSoundOut\\DeviceFreq"));
        if (!digits || (!IsAudioRate(v) && !(isDeviceFreq && v == 0))) continue;
        bool outputish = ContainsI(where, AR_T("output")) || ContainsI(where, AR_T("sound")) ||
                         ContainsI(where, AR_T("playback")) || ContainsI(where, AR_T("player"));
        bool rateish = ContainsI(key, AR_T("freq")) || ContainsI(key, AR_T("rate")) || ContainsI(key, AR_T("hz"));
        if (!outputish || !rateish) continue;
        IniRateKey k{where, v};
        if (isDeviceFreq) r.insert(r.begin(), k);
        else r.push_back(k);
    }
    return r;
}

// AIMP's output device from its configuration (e.g. "WASAPI: Speakers"). Fallback for AIMP 4, which
// has no AIMP_PLAYER_PROPID_OUTPUT; the value is the same as in the AIMP 5/6 property.
inline tstring ConfiguredAimpOutput() {
    auto cfg = Service<IAIMPServiceConfig>(IID_IAIMPServiceConfig);
    auto key = MakeString(AR_T("AIMPSoundOut\\DeviceName"));
    Ptr<IAIMPString> s;
    if (!cfg || !key || Failed(cfg->GetValueAsString(key.Get(), s.Out())) || !s) return tstring();
    return FromString(s.Get());
}

struct ResumeInfo {
    tstring file;
    double position = 0;
    uint32_t rate = 0;
    long long time = 0;  // Unix time of the restart
    tstring windows;     // Windows: AIMP's windows before the restart (win::SaveWindowsLine)
};

class AimpOutputSync {
public:
    tstring profileDir;
    ResumeInfo resume;  // after a restart by the plugin
    AimpVersionInfo aimpVersion;
    bool supportsAuto = false;  // AIMP 6.00 RC 2+ (build >= 3100): has "Auto *" (DeviceFreq = 0)

    tstring ResumePath() const { return profileDir + AR_T("PreventResampling.resume"); }

    void DetectVersion() {
        aimpVersion = QueryAimpVersion();
        supportsAuto = aimpVersion.SupportsAutoRate();
    }

    // Rate AIMP currently plays with (0 = unknown, kAimpAutoRate = "Auto *" in AIMP 6.00 RC 2+).
    // The plugin never changes the value inside the running AIMP directly, so the configuration value
    // is the one AIMP uses.
    tstring rateKey;
    uint32_t AimpRate() {
        if (!aimpVersion.version) DetectVersion();
        auto keys = FindAimpRateKeys(profileDir);
        if (keys.empty()) return 0;
        rateKey = keys.front().path;
        INT32 cur = (INT32)keys.front().value;
        auto cfg = Service<IAIMPServiceConfig>(IID_IAIMPServiceConfig);
        auto key = MakeString(rateKey);
        if (cfg && key) cfg->GetValueAsInt32(key.Get(), &cur);
        if (cur == 0 && supportsAuto && EqualsI(rateKey, AR_T("AIMPSoundOut\\DeviceFreq"))) return kAimpAutoRate;
        return cur > 0 ? (uint32_t)cur : 0;
    }

    // The same without reading AIMP.ini again (once a second while playing, see Engine::Tick): AIMP's current
    // value of the key found by AimpRate(); 0 = not known yet, kAimpAutoRate = "Auto *"
    uint32_t LiveAimpRate() {
        if (rateKey.empty()) return 0;
        auto cfg = Service<IAIMPServiceConfig>(IID_IAIMPServiceConfig);
        auto key = MakeString(rateKey);
        INT32 cur = 0;
        if (!cfg || !key || Failed(cfg->GetValueAsInt32(key.Get(), &cur))) return 0;
        if (cur == 0 && supportsAuto && EqualsI(rateKey, AR_T("AIMPSoundOut\\DeviceFreq"))) return kAimpAutoRate;
        return cur > 0 ? (uint32_t)cur : 0;
    }

    // While plugins load, AIMP has not opened its output yet: AIMP_PLAYER_PROPID_OUTPUT still names the
    // default device ("Windows Default"), whatever is selected. The output AIMP will use is the one in its
    // settings; the output really used is logged with every track ("AIMP output: ...").
    void LogDiagnostics(IAIMPServicePlayer* player) {
        DetectVersion();
        if (aimpVersion.version) {
            int maj = aimpVersion.version / 1000;
            int min = (aimpVersion.version % 1000) / 10;
            tstring vs = Num(maj) + AR_T(".") + (min < 10 ? AR_T("0") : AR_T("")) + Num(min) +
                         AR_T(" build ") + Num(aimpVersion.build);
            if (supportsAuto) vs += AR_T(" (native Auto rate supported)");
            Log(AR_T("AIMP version: ") + vs);
        }
        tstring configured = ConfiguredAimpOutput();
        if (!configured.empty()) {
            Log(AR_T("AIMP output (from AIMP's settings): ") + configured);
        } else {
            Ptr<IAIMPPropertyList> pl;
            Ptr<IAIMPString> s;
            if (player && Succeeded(player->QueryInterface(IID_IAIMPPropertyList, pl.OutV())) && pl &&
                Succeeded(pl->GetValueAsObject(AIMP_PLAYER_PROPID_OUTPUT, IID_IAIMPString, s.OutV())) && s)
                Log(AR_T("AIMP output: not set in AIMP's settings (AIMP reports ") + FromString(s.Get()) +
                    AR_T(" - the output of each track is logged with it)"));
            else
                Log(AR_T("AIMP output: not set in AIMP's settings (default device)"));
        }
        auto keys = FindAimpRateKeys(profileDir);
        if (keys.empty()) Log(AR_T("AIMP.ini: no output sample rate found (") + profileDir + AR_T("AIMP.ini)"));
        for (auto& k : keys)
            Log(AR_T("AIMP.ini: ") + k.path + AR_T(" = ") + Num(k.value) +
                (k.value == 0 && supportsAuto ? tstring(AR_T(" (Auto)")) : tstring()));
    }

    // ---- Continue after a restart: small text file in the profile folder
    void SaveResume(const ResumeInfo& r) {
        std::string data = ToUtf8(r.file) + "\n" + std::to_string((long long)(r.position * 1000)) + "\n" +
                           std::to_string(r.rate) + "\n" + std::to_string(r.time) + "\n" + ToUtf8(r.windows) + "\n";
#ifdef _WIN32
        FILE* f = _wfopen(ResumePath().c_str(), L"wb");
#else
        FILE* f = fopen(ResumePath().c_str(), "wb");
#endif
        if (!f) return;
        fwrite(data.data(), 1, data.size(), f);
        fclose(f);
    }

    // Reads and deletes the file; only valid if the restart happened moments ago
    void LoadResume() {
        resume = ResumeInfo();
#ifdef _WIN32
        FILE* f = _wfopen(ResumePath().c_str(), L"rb");
#else
        FILE* f = fopen(ResumePath().c_str(), "rb");
#endif
        if (!f) return;
        std::string data;
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, n);
        fclose(f);
#ifdef _WIN32
        _wremove(ResumePath().c_str());
#else
        remove(ResumePath().c_str());
#endif
        std::vector<std::string> parts;
        std::string cur;
        for (char c : data) {
            if (c == '\n') { parts.push_back(cur); cur.clear(); }
            else if (c != '\r') cur += c;
        }
        if (parts.size() < 4) return;
        long long t = atoll(parts[3].c_str());
        if (t <= 0 || (long long)time(nullptr) - t > 120) return;
#ifdef _WIN32
        int len = MultiByteToWideChar(CP_UTF8, 0, parts[0].data(), (int)parts[0].size(), nullptr, 0);
        resume.file.resize(len);
        if (len > 0) MultiByteToWideChar(CP_UTF8, 0, parts[0].data(), (int)parts[0].size(), &resume.file[0], len);
#else
        resume.file = parts[0];
#endif
        resume.position = atoll(parts[1].c_str()) / 1000.0;
        resume.rate = (uint32_t)atol(parts[2].c_str());
        resume.time = t;
        if (parts.size() >= 5) resume.windows = FromUtf8(parts[4]);
    }
};

}  // namespace ar
