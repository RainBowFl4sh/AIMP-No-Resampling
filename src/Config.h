// Settings. Stored in the plugin's own file %APPDATA%\AIMP\PreventResampling.ini (see Ini.h);
// read and written on AIMP's main thread only.
#pragma once
#include "AimpUtil.h"
#include "Ini.h"
#include "Lang.h"

namespace ar {

enum class OutputMode : int {
    Auto = 0,         // detect from AIMP's output device
    Shared = 1,       // Windows: WASAPI shared -> set the Windows default format
    Exclusive = 2,    // Windows: WASAPI exclusive (event/push) -> AIMP opens the device itself
    Asio = 3,         // Windows: ASIO
    PipeWire = 4,     // Linux: set the graph rate via clock.force-rate
    Direct = 5,       // Linux: ALSA direct, nothing to do
    DirectSound = 6,  // Windows: DirectSound -> Windows default format + AIMP's own rate
    PulseAudio = 7,   // Linux: PulseAudio without PipeWire -> AIMP's own rate, PulseAudio's settings decide the rest
};

// Outputs where AIMP plays with its own fixed rate (AIMPSoundOut\DeviceFreq): AIMP only follows the track
// if that setting changes (2.8: on the fly, see win/LiveRate.h; legacy: by restarting AIMP)
inline bool NeedsAimpRestart(OutputMode m) {
#ifndef _WIN32
    // AIMP for Linux resamples every track to its own rate, whatever the output (2.9: changed on the fly, see
    // linux/LiveRate.h)
    return m == OutputMode::PipeWire || m == OutputMode::Direct || m == OutputMode::PulseAudio;
#else
    return m == OutputMode::Exclusive || m == OutputMode::Asio || m == OutputMode::DirectSound;
#endif
}

struct Config {
    // New installations start disabled so nobody's sound settings change unexpectedly
    bool enabled = false;
    OutputMode mode = OutputMode::Auto;
    bool allowMultiples = true;     // 44.1 -> 88.2 -> 176.4 etc. if a rate is not supported
    bool restoreOnExit = false;     // restore the original rates when AIMP closes
    bool autoTiming = true;         // waits based on the detected hardware
    int settleMs = 150;             // manual wait after switching (autoTiming off)

    // Highest rate the plugin switches to (General tab); 0 = no limit. A track above it plays at the highest
    // rate of its family below the limit (192 -> 96, 176.4 -> 88.2 kHz) and AIMP resamples it.
    uint32_t maxRate = 0;
    static const uint32_t* MaxRates(size_t* n) {
        static const uint32_t r[] = {0, 384000, 192000, 96000, 48000};  // order of the drop-down list
        *n = sizeof(r) / sizeof(r[0]);
        return r;
    }

    // Exceptions (General tab): the output stays as it is for these tracks
    bool skipLossy = false;         // lossy formats (MP3, AAC, Ogg Vorbis, Opus ...)
    tstring skipList;               // folders (full path or folder name) and playlist names, separated by ';'

    // Windows shared mode: the device format follows the track's bit depth too (Output tab, off by default)
    bool matchBitDepth = false;

    // ASIO / WASAPI exclusive / DirectSound: since 2.8 AIMP's own rate is changed on the fly (always, while
    // the plugin is enabled). Legacy: restart AIMP with the new rate instead (the method of 2.5-2.7; own key,
    // so the old "RestartAimp" of 2.7 does not switch it on)
    bool legacyRestart = false;
    bool seamlessRestart = true;    // legacy: show a still image of AIMP while it restarts
    // 2.9.1: on AIMP 6.00 RC 2+ (WASAPI exclusive, direct ASIO, ALSA direct), bypass AIMP's native "Auto *"
    // and let the plugin switch AIMP's fixed rate directly instead (keeps gapless playback & crossfade on
    // matching rates, like pre-2.9.1)
    bool legacyDirectRate = false;

    // Bit-perfect mode (Output tab): switches off everything in AIMP that changes the signal and
    // restores it when switched off again (see BitPerfect.h)
    bool bitPerfect = false;
    bool bpVolume100 = false;       // also AIMP's volume to 100 %
    bool bpNoGapless = false;       // also a short pause between tracks instead of gapless playback
    // The mode only works while the plugin is enabled; a disabled plugin leaves AIMP as it was
    bool BitPerfectOn() const { return enabled && bitPerfect; }

    tstring windowsDevice;          // part of the Windows device name; empty = automatic
    tstring extraDevices;           // more devices to switch, name parts separated by ';'
    tstring asioDriver;             // empty = taken from AIMP's output
    bool asioForce = false;         // set the ASIO driver rate directly (normally AIMP does it)

    bool vmEnabled = true;          // resolve the Voicemeeter chain
    bool vmEngineRate = true;       // set Option.sr to the track rate
    bool vmAsioRate = true;         // Option.ASIOsr = 1 (ASIO device on A1 follows Option.sr)
    bool vmAllBuses = true;         // switch the Windows devices on A2..A5 too, not only A1
    int vmBusMask = 0x1E;           // 2.8.1: which of A2..A5 (bit 1..4) with vmAllBuses; A1 always
    bool BusSwitched(int bus) const { return bus == 0 || (vmAllBuses && (vmBusMask & (1 << bus))); }

    // 2.8.1: after this long without playback, AIMP, Voicemeeter and the devices go back to the rates from
    // before the plugin changed them (Advanced tab)
    bool idleRestore = false;
    int idleSeconds = 30;
    // 2.8.1 (P6): at the end of a track, AIMP stops after it if the next one needs another rate; the plugin
    // switches and starts the next track then (automatic track changes only)
    bool preSwitch = false;

    // Update check (About tab)
    bool updateCheck = true;        // look for a new release on GitHub
    int updateInterval = 2;         // 0 = every AIMP start, 1 = daily, 2 = weekly, 3 = monthly
    bool updateAutoInstall = false; // download a new version and open it in AIMP (once per version)

    LanguageSetting language = LanguageSetting::Auto;  // Advanced tab; auto = AIMP's language

    static const TChar* Section() { return AR_T("PreventResampling"); }

    // Reads the plugin's own settings file (see Ini.h). A missing file means a new installation:
    // everything stays at the defaults above, in particular the plugin stays disabled.
    // i: the settings file, or an exported file (Advanced tab -> Import)
    void Load(Ini& i = Ini::Get()) {
        const tstring s = Section();
        enabled = i.Bool(s, AR_T("Enabled"), enabled);
        int m = (int)i.Int(s, AR_T("Mode"), (int)mode);
        if (m >= 0 && m <= 7) mode = (OutputMode)m;
        allowMultiples = i.Bool(s, AR_T("AllowMultiples"), allowMultiples);
        restoreOnExit = i.Bool(s, AR_T("RestoreOnExit"), restoreOnExit);
        autoTiming = i.Bool(s, AR_T("AutoTiming"), autoTiming);
        settleMs = (int)(std::max)(0LL, (std::min)(i.Int(s, AR_T("SettleMs"), settleMs), 5000LL));
        long long mr = i.Int(s, AR_T("MaxRate"), (long long)maxRate);
        size_t nr = 0;
        const uint32_t* rates = MaxRates(&nr);
        maxRate = 0;  // only the values of the list (anything else = no limit)
        for (size_t k = 0; k < nr; k++)
            if ((long long)rates[k] == mr) maxRate = rates[k];
        skipLossy = i.Bool(s, AR_T("SkipLossy"), skipLossy);
        skipList = i.Str(s, AR_T("SkipFoldersPlaylists"), skipList);
        matchBitDepth = i.Bool(s, AR_T("MatchBitDepth"), matchBitDepth);
        legacyRestart = i.Bool(s, AR_T("LegacyRestart"), legacyRestart);
        seamlessRestart = i.Bool(s, AR_T("SeamlessRestart"), seamlessRestart);
        legacyDirectRate = i.Bool(s, AR_T("LegacyDirectRate"), legacyDirectRate);
        bitPerfect = i.Bool(s, AR_T("BitPerfect"), bitPerfect);
        bpVolume100 = i.Bool(s, AR_T("BitPerfectVolume100"), bpVolume100);
        bpNoGapless = i.Bool(s, AR_T("BitPerfectNoGapless"), bpNoGapless);
        windowsDevice = i.Str(s, AR_T("WindowsDevice"), windowsDevice);
        extraDevices = i.Str(s, AR_T("ExtraDevices"), extraDevices);
        asioDriver = i.Str(s, AR_T("AsioDriver"), asioDriver);
        asioForce = i.Bool(s, AR_T("AsioForce"), asioForce);
        vmEnabled = i.Bool(s, AR_T("VoicemeeterEnabled"), vmEnabled);
        vmEngineRate = i.Bool(s, AR_T("VoicemeeterEngineRate"), vmEngineRate);
        vmAsioRate = i.Bool(s, AR_T("VoicemeeterAsioRate"), vmAsioRate);
        vmAllBuses = i.Bool(s, AR_T("VoicemeeterAllBuses"), vmAllBuses);
        vmBusMask = (int)i.Int(s, AR_T("VoicemeeterBusMask"), vmBusMask) & 0x1E;
        idleRestore = i.Bool(s, AR_T("IdleRestore"), idleRestore);
        idleSeconds = (int)(std::max)(5LL, (std::min)(i.Int(s, AR_T("IdleSeconds"), idleSeconds), 3600LL));
        preSwitch = i.Bool(s, AR_T("PreSwitchNextTrack"), preSwitch);
        updateCheck = i.Bool(s, AR_T("UpdateCheck"), updateCheck);
        updateInterval = (int)(std::max)(0LL, (std::min)(i.Int(s, AR_T("UpdateInterval"), updateInterval), 3LL));
        updateAutoInstall = i.Bool(s, AR_T("UpdateAutoInstall"), updateAutoInstall);
        if (i.Has(s, AR_T("Language"))) language = LanguageFromCode(ToUtf8(Lower(i.Str(s, AR_T("Language")))));
    }

    bool Save(Ini& i = Ini::Get()) const {
        const tstring s = Section();
        i.SetBool(s, AR_T("Enabled"), enabled);
        i.Set(s, AR_T("Mode"), (long long)mode);
        i.SetBool(s, AR_T("AllowMultiples"), allowMultiples);
        i.SetBool(s, AR_T("RestoreOnExit"), restoreOnExit);
        i.SetBool(s, AR_T("AutoTiming"), autoTiming);
        i.Set(s, AR_T("SettleMs"), (long long)settleMs);
        i.Set(s, AR_T("MaxRate"), (long long)maxRate);
        i.SetBool(s, AR_T("SkipLossy"), skipLossy);
        i.Set(s, AR_T("SkipFoldersPlaylists"), skipList);
        i.SetBool(s, AR_T("MatchBitDepth"), matchBitDepth);
        i.SetBool(s, AR_T("LegacyRestart"), legacyRestart);
        i.Remove(s, AR_T("RestartAimp"));  // 2.7's experimental option, replaced by the method without restart
        i.SetBool(s, AR_T("SeamlessRestart"), seamlessRestart);
        i.SetBool(s, AR_T("LegacyDirectRate"), legacyDirectRate);
        i.SetBool(s, AR_T("BitPerfect"), bitPerfect);
        i.SetBool(s, AR_T("BitPerfectVolume100"), bpVolume100);
        i.SetBool(s, AR_T("BitPerfectNoGapless"), bpNoGapless);
        i.Set(s, AR_T("WindowsDevice"), windowsDevice);
        i.Set(s, AR_T("ExtraDevices"), extraDevices);
        i.Set(s, AR_T("AsioDriver"), asioDriver);
        i.SetBool(s, AR_T("AsioForce"), asioForce);
        i.SetBool(s, AR_T("VoicemeeterEnabled"), vmEnabled);
        i.SetBool(s, AR_T("VoicemeeterEngineRate"), vmEngineRate);
        i.SetBool(s, AR_T("VoicemeeterAsioRate"), vmAsioRate);
        i.SetBool(s, AR_T("VoicemeeterAllBuses"), vmAllBuses);
        i.Set(s, AR_T("VoicemeeterBusMask"), (long long)vmBusMask);
        i.SetBool(s, AR_T("IdleRestore"), idleRestore);
        i.Set(s, AR_T("IdleSeconds"), (long long)idleSeconds);
        i.SetBool(s, AR_T("PreSwitchNextTrack"), preSwitch);
        i.SetBool(s, AR_T("UpdateCheck"), updateCheck);
        i.Set(s, AR_T("UpdateInterval"), (long long)updateInterval);
        i.SetBool(s, AR_T("UpdateAutoInstall"), updateAutoInstall);
        i.Set(s, AR_T("Language"), FromUtf8(LanguageCode(language)));
        if (i.Save()) return true;
        Log(AR_T("Could not write ") + i.Path());
        return false;
    }
};

}  // namespace ar
