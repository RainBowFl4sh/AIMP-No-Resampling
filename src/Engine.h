// Connects AIMP with the RateController: collects events on the main thread, performs the
// switching on a worker thread and keeps the statistics.
#pragma once
#include <condition_variable>
#ifndef _WIN32
#include <dlfcn.h>
#include <sys/stat.h>
#endif
#include <functional>
#include <map>

#include "AimpOutput.h"
#include "BitPerfect.h"
#include "AimpUtil.h"
#include "Hardware.h"
#include "RateController.h"
#include "Rules.h"
#include "Updater.h"
#include "apiFileManager.h"
#include "apiMessages.h"
#include "apiPlayer.h"
#include "apiPlaylists.h"
#include "apiThreading.h"
#ifdef _WIN32
#include "win/LiveRate.h"
#include "win/Restart.h"
#else
#include "linux/LiveRate.h"
#include "linux/Restart.h"
#endif

namespace ar {

#ifdef _WIN32
namespace plat = win;  // AIMP's own rate without restart: win/LiveRate.h, linux/LiveRate.h (same interface)
#else
namespace plat = lnx;
#endif

class Task : public ComObject<IAIMPTask> {
    std::function<void()> fn_;

protected:
    bool Supports(REFIID riid) override { return EqualGUID(riid, IID_IAIMPTask); }

public:
    explicit Task(std::function<void()> f) : fn_(std::move(f)) {}
    void WINAPI Execute(IAIMPTaskOwner*) override { fn_(); }
};

struct Job {
    TrackInfo track;
    Config cfg;
    tstring file;
    Ptr<IAIMPPlaylistItem> item;
    unsigned gen = 0;
    bool selfRestart = false;   // playback restarted by the plugin itself (not counted)
    bool outputChange = false;  // checked again because an output changed (B5)
    int64_t startedMs = 0;      // NowMs() when AIMP reported the track (timing line in the log)
    bool preStart = false;      // 2.8.1 (P6): AIMP stopped before this track - switch, then start it
};

class Engine {
public:
    Ptr<IAIMPServicePlayer> player;
    Ptr<IAIMPServiceThreads> threads;
    Config cfg;                // read/written on the main thread only
    Stats stats;
    Hardware hw;               // detected once at start-up
    Updater updater;           // About tab: update check (main thread)
    AimpOutputSync aimpSync;   // main thread only
    BitPerfect bitPerfect;     // main thread only
    std::function<void()> onStatsChanged;  // main thread; refreshes the settings page
    std::function<void()> onEnabledChanged;  // main thread; the plugin was switched on or off (menu, page)
    std::function<void()> beforeRestart;     // main thread, AIMP is about to restart: remember the open windows

private:
    std::thread worker_;
    std::mutex m_;
    std::condition_variable cv_;
    std::atomic<bool> quit_{false};
    double pendingSeek_ = 0;  // AIMP 4: position to seek to once the track is open (main thread)
    std::atomic<bool> selfRestart_{false};  // AIMP is being closed by the plugin to apply a new rate
    std::thread watcher_;                   // update: waits for AIMP to install the new plugin files
    std::atomic<bool> watchStop_{false};
    bool sessionLoaded_ = false;            // worker only
    bool waitForVm_ = false;                // worker only: switch as soon as Voicemeeter runs
    bool has_ = false;
    std::atomic<bool> done_{false};
    Job job_;
    std::atomic<unsigned> gen_{0};
    // Protection against endless loops if a device ignores the switch
    tstring lastFile_;
    uint32_t lastRate_ = 0;
    uint32_t lastLiveTarget_ = 0;
    int64_t lastTime_ = 0;
    std::atomic<bool> configDirty_{false};  // settings changed on main thread: re-evaluate same track once
    tstring restartFile_;  // main thread only: file the plugin is restarting right now
    bool patchesHandedOver_ = false;  // main thread: a restart helper writes the bit-perfect values
    bool resumed_ = false;
    bool waitingForPlay_ = false;  // main thread only: a track was loaded while AIMP was not playing
    tstring handledFile_;          // main thread only: file of the last track the plugin looked at
    Config shutdownCfg_;

    // ---- B5: outputs that change while a track plays (main thread unless noted)
    tstring lastOutput_;           // AIMP's output when the current track was handled
    uint32_t lastAimpRate_ = 0;    // AIMP's own output rate (AIMPSoundOut\DeviceFreq) at that time
    int outputRechecks_ = 0;       // checks of the current track because of a change (at most 3 per track)
    bool pendingOutputChange_ = false;
    bool handledSkipped_ = false;  // the current track is a stream or an exception: nothing to check again
    std::atomic<bool> applying_{false};     // worker is switching right now
    std::atomic<int64_t> lastApplyEnd_{0};  // NowMs() when the worker last switched something
    std::atomic<int64_t> winChangedAt_{0};  // Windows: last change of a device (DeviceWatcher, another thread)
    std::atomic<int> winWhat_{0};
    std::atomic<int> vmChanged_{0};         // worker: Voicemeeter's A1-A5 devices or engine rate changed
    // worker only: the Voicemeeter state after the last switch, compared every 2 s while AIMP plays into it
    bool vmWatch_ = false;
    tstring vmBuses_;
    uint32_t vmRate_ = 0;
    // 2.8: AIMP's rate list per AIMP output, as read from its preferences (worker only)
    std::map<tstring, std::vector<uint32_t>> aimpLists_;
    // 2.9.1: whether AIMP's preferences dropdown offers "Auto *" for that output (AIMP 6.00 RC 2+)
    std::map<tstring, bool> aimpHasAuto_;
    std::atomic<bool> livePending_{false};  // AIMP's preferences were open: switch when they are closed (Tick)
    int liveFailures_ = 0;  // worker: changes in a row where AIMP's preferences could not be used (3 = given up)
    // 2.8.1: timing line of a switch that restarts playback; finished and written when AIMP reports the track
    // again (main thread, OnStreamStart) or by the worker if that does not happen
    // 2.8.1: idle restore (worker only): AIMP's rate before the plugin changed it, start of the pause
    uint32_t aimpStartRate_ = 0;
    int64_t idleSince_ = 0;
    bool aimpChangedByPlugin_ = false;
    // 2.9: switched off while AIMP's preferences were open (e.g. on the plugin's own page): AIMP's rate goes back
    // as soon as they are closed (Tick)
    std::atomic<bool> restoreWhenClosed_{false};
    // Set by the main thread, read by the worker without waiting for the main thread (which may be closing AIMP)
    std::atomic<bool> idleOn_{false}, playing_{false}, terminating_{false};
    std::atomic<int> idleSecs_{30};
    bool restoreReq_ = false;  // under m_: the plugin was switched off - put the rates back
    // 2.8.1 (P6, main thread): AIMP stops after the current track because the next one needs another rate
    bool preArmed_ = false;
    int64_t preEndAt_ = 0;
    Ptr<IAIMPPlaylistItem> preItem_;
    int64_t lastVmCheck_ = 0;
    // 2.9, Linux (worker only): PipeWire's default output while AIMP plays into PipeWire - another device chosen in
    // the desktop's sound settings may need another rate (checked every 3 s like Voicemeeter)
    bool pwWatch_ = false;
    tstring pwSink_;
    std::mutex timingM_;
    tstring pendingTiming_;
    int64_t pendingStarted_ = 0, pendingStopped_ = 0;

    static tstring Ms(int64_t ms) { return Num((long long)(ms < 0 ? 0 : ms)); }

    // Main thread or worker: writes the pending timing line (playingAgain = NowMs() when AIMP reported the
    // track again, 0 = not reported)
    void FlushTiming(int64_t playingAgain) {
        tstring line;
        int64_t started = 0, stopped = 0;
        {
            std::lock_guard<std::mutex> l(timingM_);
            if (pendingTiming_.empty()) return;
            line.swap(pendingTiming_);
            started = pendingStarted_;
            stopped = pendingStopped_;
        }
        if (playingAgain)
            line += AR_T(" | silence ") + Ms(playingAgain - stopped) + AR_T(" ms | track start to playing again ") +
                    Ms(playingAgain - started) + AR_T(" ms");
        else
            line += AR_T(" | AIMP did not report the track again within 2 s");
        Log(line);
    }

    void OnMain(std::function<void()> f, bool wait) {
        if (quit_) return;  // Finalize waits on the main thread -> do not block
        Ptr<IAIMPTask> t;
        Task* raw = new Task(std::move(f));
        raw->AddRef();
        *t.Out() = raw;
        threads->ExecuteInMainThread(t.Get(), wait ? AIMP_SERVICE_THREADS_FLAGS_WAITFOR : 0);
    }

public:
    // AIMP's current output (AIMP 4: from its settings); main thread
    tstring AimpOutput() {
        Ptr<IAIMPPropertyList> pl;
        if (Failed(player->QueryInterface(IID_IAIMPPropertyList, pl.OutV())) || !pl) return tstring();
        Ptr<IAIMPString> s;
        if (Failed(pl->GetValueAsObject(AIMP_PLAYER_PROPID_OUTPUT, IID_IAIMPString, s.OutV())) || !s)
            return ConfiguredAimpOutput();  // AIMP 4
        return FromString(s.Get());
    }

private:
    // Prepares the restart with a new output rate (main thread): resume file, helper process and,
    // in seamless mode, waits until the still image is on screen. AIMP itself is closed
    // asynchronously afterwards (see Handle). false = not possible.
    bool RestartAimpForRate(const tstring& file, double pos, uint32_t hz, bool seamless) {
#ifdef _WIN32
        if ((hz && aimpSync.rateKey.empty()) || aimpSync.profileDir.empty()) return false;
        ResumeInfo r;
        r.file = file;
        r.position = pos;
        r.rate = hz;
        r.time = (long long)time(nullptr);
        r.windows = win::SaveWindowsLine();
        aimpSync.SaveResume(r);
        bool background = !r.windows.empty() && r.windows[0] == L'0';
        HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, win::ReadyEventName(GetCurrentProcessId()).c_str());
        tstring patches = BpPatchText(bitPerfect.Pending(cfg));
        if (!win::LaunchRestartHelper(hz, aimpSync.profileDir + AR_T("AIMP.ini"), aimpSync.rateKey, seamless, background, patches)) {
            if (ready) CloseHandle(ready);
            return false;
        }
        if (ready) {
            // The helper signals when the still image is on screen. A slow start (e.g. a virus scanner
            // checking rundll32) must not close AIMP before that, or the restart is visible.
            if (WaitForSingleObject(ready, seamless ? 6000 : 1000) != WAIT_OBJECT_0 && seamless)
                Log(AR_T("Restart helper did not answer in time - AIMP closes without still image"));
            CloseHandle(ready);
        }
        patchesHandedOver_ = true;
        if (beforeRestart) beforeRestart();
        Log(hz ? AR_T("Restarting AIMP with ") + Khz(hz) + AR_T(" (") + aimpSync.rateKey + AR_T(")")
               : tstring(AR_T("Restarting AIMP to apply the bit-perfect mode")));
        return true;
#else
        // Linux: no still image - AIMP closes and the helper starts it again once the values are written
        (void)seamless;
        if ((hz && aimpSync.rateKey.empty()) || aimpSync.profileDir.empty()) return false;
        ResumeInfo r;
        r.file = file;
        r.position = pos;
        r.rate = hz;
        r.time = (long long)time(nullptr);
        aimpSync.SaveResume(r);
        tstring patches = BpPatchText(bitPerfect.Pending(cfg));
        if (!lnx::LaunchRestartHelper(hz, aimpSync.profileDir + AR_T("AIMP.ini"), aimpSync.rateKey, patches, true)) return false;
        patchesHandedOver_ = true;
        if (beforeRestart) beforeRestart();
        Log(hz ? AR_T("Restarting AIMP with ") + Khz(hz) + AR_T(" (") + aimpSync.rateKey + AR_T(")")
               : tstring(AR_T("Restarting AIMP to apply the bit-perfect mode")));
        return true;
#endif
    }

    // Worker, P6: the track AIMP stopped before is started once the switch is done (whatever happens in Handle)
    struct PreStartGuard {
        Engine* e;
        Job* j;
        ~PreStartGuard() {
            if (!j->preStart || e->quit_ || e->gen_ != j->gen) return;
            IAIMPPlaylistItem* item = j->item.Get();
            tstring file = j->file;
            e->OnMain([e = e, item, file] {
                e->restartFile_ = file;
                if (Failed(e->PlayAt(item, file, 0.0f, AIMP_SERVICE_PLAYER_FLAGS_PLAY_WITHOUT_ADDING_TO_PLAYLIST)))
                    Log(AR_T("  could not start the next track"));
            }, true);
            for (int i = 0; i < 40 && !e->quit_; i++) {
                {
                    std::lock_guard<std::mutex> l(e->timingM_);
                    if (e->pendingTiming_.empty()) break;
                }
                SleepMs(50);
            }
            e->FlushTiming(0);
        }
    };

    void Handle(Job& j, RateController& rc) {
        PreStartGuard preGuard{this, &j};
        int64_t handleStart = NowMs();
        waitForVm_ = false;
        vmWatch_ = false;
        if (configDirty_.exchange(false)) lastFile_.clear();
        if (j.outputChange) {
            lastFile_.clear();  // the situation changed: switching again is not "without effect"
            rc.ResyncVoicemeeter();
        }
        if (!sessionLoaded_) {
            // After a restart by the plugin: take over the original rates of the previous AIMP process
            sessionLoaded_ = true;
            OnMain([this, &rc] { rc.LoadSession(aimpSync.resume.time != 0); }, true);
        }
        Timing tm = Timing::For(hw, j.cfg.autoTiming, j.cfg.settleMs);
        rc.SetConfig(j.cfg, tm);
        OutputMode mode = rc.Resolve(j.track.aimpOutput);

        // Which rate does AIMP itself play with? (AIMPSoundOut\DeviceFreq; kAimpAutoRate = AIMP 6.00 RC 2+ "Auto *")
        uint32_t aimpRate = 0, actualAimpRate = 0;
        OnMain([this, &aimpRate, &actualAimpRate] {
            lastAimpRate_ = aimpRate = aimpSync.AimpRate();
            if (aimpRate == kAimpAutoRate) actualAimpRate = ActualAimpOutputRate(player.Get());
        }, true);
        if (!aimpStartRate_) aimpStartRate_ = aimpRate;  // before the plugin changes it (idle restore)
        idleSince_ = 0;
        bool aimpIsAuto = aimpRate == kAimpAutoRate;

        // ASIO / WASAPI exclusive / DirectSound / Linux: AIMP plays with its own fixed rate there (or "Auto *"
        // in AIMP 6.00 RC 2+ for exclusive / ALSA direct outputs). Since 2.8 the plugin changes that rate on the
        // fly (win/LiveRate.h, linux/LiveRate.h): devices first (Voicemeeter, DirectSound's device), then AIMP,
        // then AIMP's setting is checked. The legacy option restarts AIMP instead.
        // 2.9.1: on AIMP 6.00 RC 2+ (build >= 3100), WASAPI Exclusive, ASIO (Windows) and ALSA direct (Linux)
        // switch AIMP once to its native "Auto *" mode whenever no plugin override applies to the current track
        // (including Voicemeeter outputs: Voicemeeter's engine and Windows devices are still switched by the
        // plugin as usual, and AIMP reopens on "Auto *" at the new rate without reopening AIMP's preferences).
        // If a maximum sample rate is set, tracks within the limit still use AIMP's "Auto *", while tracks above
        // the limit temporarily override "Auto *" to the best integer-ratio rate <= MaxRate (e.g. 192 -> 96 kHz,
        // 176.4 -> 88.2 kHz) and return to "Auto *" on the next in-limit track. Background actions (Voicemeeter,
        // extra devices, bit-perfect, audio chain) still run as usual.
        bool restartOutput = NeedsAimpRestart(mode);
        bool canRestart = restartOutput && j.cfg.legacyRestart && aimpRate;
        bool live = restartOutput && !canRestart && aimpRate;
        TrackInfo t = j.track;
        tstring note;
#ifndef _WIN32
        // 2.9: AIMP for Linux built without the GTK functions the plugin needs (another toolkit): AIMP keeps its rate
        bool supported = true;
        if (live) OnMain([&supported] { supported = lnx::LiveRate::Supported(); }, true);
        if (live && !supported) {
            live = false;
            note = tstring(AR_T("AIMP's rate cannot be changed in this AIMP - devices stay at AIMP's rate (")) +
                   AimpRateLabel(aimpRate, actualAimpRate) + AR_T(")");
        }
#endif
        bool passive = restartOutput && !canRestart && !live;
        if (live) {
            bool open = false;
            OnMain([&open] { open = plat::LiveRate::PreferencesOpen(); }, true);
            if (open) {  // never touch the window the user works in
                live = false;
                passive = true;
                livePending_ = true;
                note = tstring(AR_T("AIMP's preferences are open - AIMP's rate follows when they are closed; devices stay at AIMP's rate (")) +
                       AimpRateLabel(aimpRate, actualAimpRate) + AR_T(")");
            } else if (liveFailures_ >= 3) {  // this AIMP's preferences cannot be used (see the log)
                live = false;
                passive = true;
                note = tstring(AR_T("AIMP's rate cannot be changed in this AIMP - devices stay at AIMP's rate (")) +
                       AimpRateLabel(aimpRate, actualAimpRate) + AR_T(")");
            }
        }
        if (passive) {
            if (!aimpRate) {
                stats.Update([&](Stats& s) {
                    s.modeText = ModeName(mode);
                    s.note = AR_T("AIMP's output rate unknown - nothing changed");
                    if (!j.selfRestart) s.skipped++;
                });
                if (!j.selfRestart)
                    Log(AR_T("Track ") + Khz(j.track.rate) + AR_T(" | ") + ModeName(mode) +
                        AR_T(" | AIMP's output rate unknown - nothing changed"));
                return;
            }
            // Never set t.rate to sentinel kAimpAutoRate (1): in AIMP Auto mode AIMP follows the track itself
            if (!aimpIsAuto) t.rate = aimpRate;
            else if (actualAimpRate) t.rate = actualAimpRate;
        }
        // Highest rate (General tab): 192 -> 96, 176.4 -> 88.2 kHz etc.; AIMP resamples the track then.
        // Only where the plugin follows the track: AIMP's own fixed rate where it cannot change (preferences
        // open, Linux) is AIMP's setting, and the devices behind AIMP must keep running at it.
        bool followsTrack = !passive || aimpIsAuto;
        uint32_t unlimited = t.rate, limited = followsTrack ? LimitRate(t.rate, j.cfg.maxRate) : t.rate;
        if (limited != t.rate) {
            note += tstring(note.empty() ? AR_T("") : AR_T("; ")) + AR_T("limited to ") + Khz(limited) + AR_T(" (highest rate setting)");
            t.rate = limited;
        }

        Decision d = rc.Prepare(t);
        std::vector<uint32_t> liveWanted;
        uint32_t liveTarget = 0;
        // 2.9.1: use AIMP 6.00 RC 2+ native "Auto *" for WASAPI Exclusive, ASIO (Windows) and ALSA Direct (Linux)
        // whenever no plugin rule overrides the current track. Voicemeeter's engine and Windows devices still switch
        // normally via rc.Apply(d). If MaxRate is set, tracks within the limit still use AIMP's native "Auto *";
        // tracks above MaxRate (or promoted to another rate by allowMultiples) temporarily override "Auto *" to
        // the exact target rate (e.g. 192 -> 96 kHz, 176.4 -> 88.2 kHz) and return to "Auto *" on the next normal
        // track. AIMP 4/5/6 Beta 1-8 have supportsAuto == false and stay 100% plugin-controlled.
        bool nativeAutoMode =
#ifdef _WIN32
            mode == OutputMode::Exclusive || mode == OutputMode::Asio;
#else
            mode == OutputMode::Direct;
#endif
        bool asioForced = false;
#ifdef _WIN32
        asioForced = d.asioDirect;
#endif
        bool rateLimited = limited != unlimited;
        bool rateAdjusted = !rateLimited && d.rate && d.rate != unlimited;
        bool noPluginOverride = !j.cfg.legacyDirectRate && !rateLimited && !rateAdjusted && !asioForced &&
                                !j.cfg.skipLossy && j.cfg.skipList.empty();
        bool knownNoAuto = aimpHasAuto_.count(j.track.aimpOutput) && !aimpHasAuto_[j.track.aimpOutput];
        bool useNativeAuto = live && aimpSync.supportsAuto && nativeAutoMode && noPluginOverride && !knownNoAuto;
        tstring autoBypassWhy;
        if (live && aimpSync.supportsAuto && nativeAutoMode && !useNativeAuto) {
            if (j.cfg.legacyDirectRate) autoBypassWhy = AR_T("legacy direct rate option");
            else if (rateLimited) autoBypassWhy = AR_T("track above highest rate limit");
            else if (rateAdjusted) autoBypassWhy = AR_T("output uses ") + Khz(d.rate) + AR_T(" instead of ") + Khz(unlimited);
            else if (asioForced) autoBypassWhy = AR_T("ASIO force option");
            else if (j.cfg.skipLossy) autoBypassWhy = AR_T("skip lossy formats enabled");
            else if (!j.cfg.skipList.empty()) autoBypassWhy = AR_T("exception list configured");
            else if (knownNoAuto) autoBypassWhy = AR_T("AIMP dropdown has no Auto entry");
        }

        // The rates AIMP should take; if AIMP's list for this output is known and offers none of them, AIMP
        // keeps its rate and the devices follow AIMP instead
        if (live && d.rate) {
            liveWanted = rc.LiveRates(d, t.rate);
            if (useNativeAuto) {
                // Prefer "Auto *" (kAimpAutoRate); keep the fixed rates behind it as an automatic fallback
                // in case this output does not actually offer "Auto *" in its dropdown
                liveWanted.insert(liveWanted.begin(), kAimpAutoRate);
                liveTarget = kAimpAutoRate;
            } else {
                auto known = aimpLists_.find(j.track.aimpOutput);
                if (known != aimpLists_.end()) {
                    for (uint32_t w : liveWanted)
                        if (std::find(known->second.begin(), known->second.end(), w) != known->second.end()) { liveTarget = w; break; }
                    if (!liveTarget) {
                        live = false;
                        passive = true;
                        note = tstring(AR_T("AIMP does not offer ")) + Khz(liveWanted.empty() ? t.rate : liveWanted[0]) +
                               AR_T(" for this output - devices stay at AIMP's rate (") + AimpRateLabel(aimpRate, actualAimpRate) + AR_T(")");
                        if (!aimpIsAuto) t.rate = aimpRate;
                        else if (actualAimpRate) t.rate = actualAimpRate;
                        d = rc.Prepare(t);
                    }
                } else if (!liveWanted.empty()) {
                    liveTarget = liveWanted[0];
                }
            }
        }
#ifdef _WIN32
        if (passive && !d.vm) d.apply = d.stopPlayback = false;  // nothing to keep in sync
        if (d.vmNotRunning) {
            waitForVm_ = true;
            note += tstring(note.empty() ? AR_T("") : AR_T("; ")) + AR_T("Voicemeeter is not running - switching as soon as it starts");
        }
#endif
#ifndef _WIN32
        pwWatch_ = d.mode == OutputMode::PipeWire;
        if (pwWatch_ && j.outputChange) pwSink_.clear();  // read again (CheckPipeWireDefault)
        if (pwWatch_ && pwSink_.empty()) pwSink_ = lnx::DefaultSinkName();
#endif
        tstring vmText = rc.VoicemeeterStatus();
        bool vmChain = false;
#ifdef _WIN32
        vmChain = d.vm;
#endif
        stats.Update([&](Stats& s) {
            s.modeText = ModeName(d.mode);
            if (j.cfg.mode == OutputMode::Auto) s.modeText = tstring(AR_T("Automatic -> ")) + s.modeText;
            s.chainText = d.chain;
            s.vmText = vmText;
            s.deviceRate = d.currentRate;
            s.aimpRate = aimpIsAuto ? (actualAimpRate ? actualAimpRate : d.rate) : aimpRate;
            s.note = note;
            s.mode = (int)d.mode;
            s.trackFile = j.file;
            s.endDevice = d.endName;
            s.endDeviceId = d.endId;
            s.aimpDevice = d.aimpName;
            s.aimpDeviceId = d.aimpId;
            s.limitedTo = limited != unlimited ? limited : 0;
            s.exception.clear();
            s.vmChain = vmChain;
            s.vmEngineRate = 0;
            s.hardwareText = hw.Describe() + AR_T(" -> ") + hw.SpeedName() + AR_T(" profile, ") + Num(tm.settleMs) +
                             AR_T(" ms settle time");
        });
        if (!j.selfRestart) {
            Log(AR_T("Track ") + Khz(j.track.rate) + AR_T(" | AIMP output: ") +
                (j.track.aimpOutput.empty() ? tstring(AR_T("?")) : j.track.aimpOutput) + AR_T(" | AIMP rate: ") +
                AimpRateLabel(aimpRate, actualAimpRate) + AR_T(" | ") + ModeName(d.mode) +
                (d.chain.empty() ? tstring() : AR_T(" | ") + d.chain) + (note.empty() ? tstring() : AR_T(" | ") + note));
            if (!autoBypassWhy.empty())
                Log(AR_T("  AIMP Auto mode bypassed (") + autoBypassWhy + AR_T(") - switching AIMP rate directly"));
        }
        if (!d.info.empty()) Log(d.info);
        if (!d.rate) {
            if (d.info.empty()) Log(AR_T("No suitable rate found for ") + Khz(t.rate));
            stats.Update([](Stats& s) { s.failures++; });
            return;
        }

        // AIMP itself has to play with the target rate -> otherwise restart it with the new rate
        bool aimpNeeds = canRestart && aimpRate != d.rate;
        if (aimpNeeds && aimpSync.resume.rate == d.rate && (long long)time(nullptr) - aimpSync.resume.time < 90) {
            Log(AR_T("  AIMP did not take ") + Khz(d.rate) + AR_T(" after the restart - no further restart"));
            aimpNeeds = false;
        }
        bool devApply = d.apply;
        if (aimpNeeds) d.apply = d.stopPlayback = true;
        // Without restart: AIMP changes its output while the track keeps playing; playback only stops if
        // devices change as well (as with every other output), and AIMP takes the new rate meanwhile.
        // If useNativeAuto && aimpIsAuto, liveTarget == aimpRate == kAimpAutoRate -> liveNeeds == false
        // (AIMP's native engine handles its own rate; devApply still switches Voicemeeter / Windows devices).
        bool liveNeeds = live && liveTarget && liveTarget != aimpRate;
        if (liveNeeds) d.apply = true;
        if (!d.apply) {
            stats.Update([&](Stats& s) {
                if (!j.selfRestart) s.skipped++;
                if (!s.deviceRate) s.deviceRate = actualAimpRate ? actualAimpRate : d.rate;
                if (useNativeAuto && aimpIsAuto && s.note.empty()) s.note = AR_T("AIMP native Auto mode");
            });
            if (useNativeAuto && aimpIsAuto && !j.selfRestart)
                Log(AR_T("  AIMP native Auto mode active - AIMP switches its own rate"));
            WatchVoicemeeter(d);
            return;
        }
        uint32_t effLive = liveNeeds ? liveTarget : 0;
        if (!aimpNeeds && j.file == lastFile_ && d.rate == lastRate_ && effLive == lastLiveTarget_ && NowMs() - lastTime_ < 15000) {
            Log(AR_T("Switching to ") + Khz(d.rate) + AR_T(" has no effect - skipped for this track"));
            stats.Update([](Stats& s) { s.failures++; });
            WatchVoicemeeter(d);  // e.g. a device on A1 that keeps its format: Voicemeeter itself is still watched
            return;
        }
        if (gen_ != j.gen) return;  // another track is playing meanwhile

        Log(AR_T("  -> switching output to ") + (liveNeeds && !devApply ? AimpRateLabel(liveTarget) : Khz(d.rate)) +
            (aimpNeeds ? tstring(AR_T(" (AIMP: ")) + AimpRateLabel(aimpRate, actualAimpRate) + AR_T(" -> ") + Khz(d.rate) + AR_T(", restart)")
             : liveNeeds ? tstring(AR_T(" (AIMP: ")) + AimpRateLabel(aimpRate, actualAimpRate) + AR_T(" -> ") +
                               AimpRateLabel(liveTarget) + AR_T(", without restart)")
                         : tstring()));
        int64_t t0 = NowMs();
        double pos = 0;
        int64_t tStop = 0;
        if (d.stopPlayback && !j.preStart) {  // P6: AIMP is stopped already
            bool playing = true;
            OnMain([this, &pos, &playing] {
                playing = player->GetState() == AIMP_PLAYER_STATE_PLAYING;
                if (!playing) { waitingForPlay_ = true; return; }  // paused meanwhile: redo on play
                player->GetPosition(&pos);
                player->Stop();
            }, true);
            if (!playing) {
                Log(AR_T("  playback was paused meanwhile - switching when it continues"));
                return;
            }
            tStop = NowMs() - t0;
        }
        applying_ = true;
        if (devApply) rc.last = RateController::Times();
        // 2.8.1: when AIMP's own rate follows, that step gives the devices their time - no fixed pause before it
        bool settleNow = !(live && liveTarget && liveTarget != aimpRate);
        plat::LiveRate::Result timingLive;
        bool timingLiveUsed = false;
        // 2.8.1 (P2): devices (Windows formats, Voicemeeter's engine; Linux: PipeWire) and AIMP's own rate at the
        // same time instead of one after the other. Not for an ASIO driver the plugin sets itself: AIMP needs its result.
        plat::LiveRate::Result parallelLive;
#ifdef _WIN32
        bool parallel = devApply && liveNeeds && !d.asioDirect && !quit_ && gen_ == j.gen;
#else
        bool parallel = devApply && liveNeeds && !quit_ && gen_ == j.gen;
#endif
        uint32_t result = d.rate;
        uint32_t actualAfter = actualAimpRate;
        if (parallel) {
            std::thread dev([&rc, &d, &result] {
#ifdef _WIN32
                HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
                result = rc.Apply(d, true);  // the pause after the devices stays: AIMP is usually done earlier
#ifdef _WIN32
                if (SUCCEEDED(co)) CoUninitialize();
#endif
            });
            parallelLive = SwitchAimpLive(liveWanted, &actualAfter);
            dev.join();
        } else if (devApply) {
            result = rc.Apply(d, settleNow);
        }
        bool liveOk = true;
        uint32_t liveGot = 0;
        if (liveNeeds && !quit_ && gen_ == j.gen) {
            std::vector<uint32_t> want = liveWanted;
            if (devApply && result && result != d.rate) {
                if (useNativeAuto) want = {kAimpAutoRate, result};
                else want = {result};  // e.g. an ASIO driver set by the plugin
            }
            plat::LiveRate::Result lr = parallel ? parallelLive : SwitchAimpLive(want, &actualAfter);
            timingLive = lr;
            timingLiveUsed = true;
            if (!lr.list.empty()) {
                aimpLists_[j.track.aimpOutput] = lr.list;
                aimpHasAuto_[j.track.aimpOutput] = lr.hasAuto;
                if (useNativeAuto && !lr.hasAuto)
                    Log(AR_T("  AIMP's sample rate list for this output has no Auto entry - using direct switching"));
            }
            liveOk = lr.ok;
            liveGot = lr.got ? lr.got : aimpRate;
            // A window or list that is not found (e.g. another AIMP version): after three times in a row the
            // plugin stops trying, instead of opening AIMP's preferences in vain for every track
            if (lr.ok || lr.open || lr.busy || !lr.list.empty()) liveFailures_ = 0;
            else if (!quit_ && ++liveFailures_ == 3)
                Log(AR_T("AIMP's rate could not be changed three times in a row - not tried again until AIMP restarts. "
                         "The legacy method (ASIO / Exclusive tab) restarts AIMP instead."));
            if (lr.ok) {
                aimpChangedByPlugin_ = true;
                Log(AR_T("  AIMP: ") + AimpRateLabel(aimpRate, actualAimpRate) + AR_T(" -> ") +
                    (liveGot == kAimpAutoRate ? tstring(AR_T("Auto (native AIMP)")) : Khz(liveGot)) +
                    AR_T(" without restart (") + Num(lr.ms) + AR_T(" ms)"));
                if (!devApply) result = liveGot == kAimpAutoRate ? (actualAfter ? actualAfter : d.rate) : liveGot;
#ifdef _WIN32
                // Voicemeeter's ASIO driver runs at the engine rate, whatever AIMP asks for: both must match.
                // In AIMP 6 native Auto mode (kAimpAutoRate), AIMP adopts the driver's rate when playback resumes.
                uint32_t eng = d.vm && d.mode == OutputMode::Asio ? win::Voicemeeter::Get().EngineRate() : 0;
                if (eng && liveGot == kAimpAutoRate) {
                    if (eng == d.rate)
                        Log(AR_T("  Voicemeeter's engine: ") + Khz(eng) + AR_T(", AIMP: Auto (native AIMP)"));
                    else
                        Log(AR_T("  Voicemeeter's engine runs at ") + Khz(eng) + AR_T(", not ") + Khz(d.rate) +
                            AR_T(" - AIMP Auto will follow Voicemeeter"));
                } else if (eng && eng != liveGot) {
                    Log(AR_T("  Voicemeeter's engine runs at ") + Khz(eng) + AR_T(", not ") + AimpRateLabel(liveGot) +
                        AR_T(" - AIMP follows Voicemeeter"));
                    win::LiveRate::Result again = SwitchAimpLive({eng});
                    timingLive.ms += again.ms;
                    if (again.got) liveGot = again.got;
                    liveOk = false;
                    result = 0;
                } else if (eng) {
                    Log(AR_T("  Voicemeeter's engine and AIMP: ") + Khz(eng));
                }
#endif
            } else {
                if (lr.open) livePending_ = true;
                Log(AR_T("  AIMP's rate stays at ") + AimpRateLabel(liveGot, actualAfter) + AR_T(": ") + lr.why +
                    (lr.list.empty() ? tstring() : AR_T(" (AIMP offers ") + RateList(lr.list) + AR_T(")")));
                // The devices behind AIMP have to run at AIMP's rate (Voicemeeter's ASIO driver would play at
                // the wrong speed otherwise): back to it
                uint32_t backRate = liveGot == kAimpAutoRate ? actualAfter : liveGot;
                if (devApply && backRate && backRate != d.rate) {
                    TrackInfo back = t;
                    back.rate = backRate;
                    Decision b = rc.Prepare(back);
                    if (b.rate && b.apply) {
                        Log(AR_T("  devices back to AIMP's rate ") + Khz(backRate));
                        rc.Apply(b);
                    }
                }
                result = 0;
            }
        }
        lastApplyEnd_ = NowMs();
        applying_ = false;
        int64_t dt = NowMs() - t0;
        lastFile_ = j.file;
        lastRate_ = d.rate;
        lastLiveTarget_ = effLive;
        lastTime_ = NowMs();
        stats.Update([&](Stats& s) {
            if (result) {
                s.switches++;
                s.lastSwitchMs = dt;
                s.switchMsTotal += dt;
                s.deviceRate = result;
                if (aimpIsAuto && !liveNeeds) s.aimpRate = result;
            } else {
                s.failures++;
            }
#ifdef _WIN32
            if (d.vm && devApply && d.vmEngine) s.vmRestarts++;
#endif
            if (liveNeeds) {
                if (liveGot) s.aimpRate = liveGot == kAimpAutoRate ? (actualAfter ? actualAfter : d.rate) : liveGot;
                if (liveOk) {
                    s.aimpLive++;
                    if (liveGot == kAimpAutoRate && s.note.empty()) s.note = AR_T("AIMP native Auto mode");
                } else {
                    s.note = tstring(AR_T("AIMP's rate could not be changed - it stays at ")) + AimpRateLabel(liveGot, actualAfter);
                }
                if (!liveOk && devApply && liveGot != kAimpAutoRate) s.deviceRate = liveGot;
            }
        });
        WatchVoicemeeter(d);

        // 2.8.1: how long each step took (P1). AIMP's own restart (legacy) logs its own time.
        tstring timing;
        if (!aimpNeeds) {
            auto part = [&timing](const TChar* name, int64_t ms) {
                timing += tstring(AR_T(" | ")) + name + AR_T(" ") + Ms(ms) + AR_T(" ms");
            };
            timing = AR_T("  Timing: wait ") + Ms(handleStart - j.startedMs) + AR_T(" ms");
            part(AR_T("check"), t0 - handleStart);
            if (d.stopPlayback && !j.preStart) part(AR_T("stop"), tStop);
            if (devApply) {
                if (rc.last.devices >= 5) part(AR_T("devices"), rc.last.devices);
                if (rc.last.asio >= 5) part(AR_T("ASIO"), rc.last.asio);
                if (rc.last.vm >= 5) part(AR_T("Voicemeeter"), rc.last.vm);
                part(AR_T("settle"), rc.last.settle);
            }
            if (timingLiveUsed) {
                part(AR_T("AIMP"), timingLive.ms);
                if (timingLive.msPage)
                    timing += AR_T(" (open ") + Ms(timingLive.msPage) + AR_T(", apply ") +
                              Ms(timingLive.msConfirmed ? timingLive.msConfirmed - timingLive.msPage : 0) +
                              (timingLive.msConfirmed && timingLive.ms > timingLive.msConfirmed
                                   ? AR_T(", close ") + Ms(timingLive.ms - timingLive.msConfirmed)
                                   : tstring(AR_T(", closes in the background"))) +
                              AR_T(")");
            }
            if (parallel) timing += AR_T(" | devices and AIMP at the same time");
            part(AR_T("switch"), dt);
            if (j.preStart) {  // finished when the next track plays (PreStartGuard, OnStreamStart)
                std::lock_guard<std::mutex> l(timingM_);
                pendingTiming_ = timing + AR_T(" | before the next track started");
                pendingStarted_ = pendingStopped_ = j.startedMs;
                timing.clear();
            } else if (!d.stopPlayback) {
                Log(timing + AR_T(" | track kept playing"));
                timing.clear();
            }
        }
        if (quit_ || gen_ != j.gen) return;

        if (aimpNeeds) {
            tstring file = j.file;
            uint32_t hz = d.rate;
            bool seamless = j.cfg.seamlessRestart;
            bool restarting = false;
            OnMain([this, file, pos, hz, seamless, &restarting] { restarting = RestartAimpForRate(file, pos, hz, seamless); }, true);
            if (restarting) {
                selfRestart_ = true;  // keep the new rates when this AIMP closes (see Run)
                stats.Update([](Stats& s) { s.aimpRestarts++; });
                // Do not wait: while closing, AIMP calls Finalize, which waits for this worker
                OnMain([] {
                    auto sd = Service<IAIMPServiceShutdown>(IID_IAIMPServiceShutdown);
                    if (!sd || Failed(sd->Shutdown(AIMP_SERVICE_SHUTDOWN_FLAGS_CLOSE_APP | AIMP_SERVICE_SHUTDOWN_FLAGS_NO_CONFIRM)))
                        Log(AR_T("AIMP could not be closed"));
                }, false);
                return;  // continues after the start (ResumeAfterRestart)
            }
        }
        if (d.stopPlayback && !j.preStart) {
            IAIMPPlaylistItem* item = j.item.Get();
            tstring file = j.file;
            float offset = pos > 1.0 ? (float)pos : 0.0f;  // continue at the same position
            if (!timing.empty()) {
                std::lock_guard<std::mutex> l(timingM_);
                pendingTiming_ = timing;
                pendingStarted_ = j.startedMs;
                pendingStopped_ = t0 + (d.stopPlayback ? tStop : 0);
            }
            OnMain([this, item, file, offset] {
                restartFile_ = file;
                PlayAt(item, file, offset, AIMP_SERVICE_PLAYER_FLAGS_PLAY_WITHOUT_ADDING_TO_PLAYLIST);
            }, true);
            // Normally written by OnStreamStart already; otherwise after 2 s without the time
            for (int i = 0; i < 40 && !quit_; i++) {
                {
                    std::lock_guard<std::mutex> l(timingM_);
                    if (pendingTiming_.empty()) break;
                }
                SleepMs(50);
            }
            FlushTiming(0);
        }
    }

    // Worker: remembers Voicemeeter's devices and engine rate after a switch, to notice when they change (B5)
    void WatchVoicemeeter(const Decision& d) {
#ifdef _WIN32
        vmWatch_ = d.vm;
        if (!d.vm) return;
        auto& vm = win::Voicemeeter::Get();
        vmBuses_.clear();
        for (auto& b : vm.BusDevices(true)) vmBuses_ += Num(b.first) + AR_T("=") + b.second + AR_T(";");
        vmRate_ = d.vmEngine ? d.rate : 0;  // what the plugin set (Voicemeeter may report the old value for a moment)
        uint32_t eng = vm.EngineRate();
        stats.Update([&](Stats& s) { s.vmEngineRate = eng; });
#else
        (void)d;
#endif
    }

    // Worker, 2.8.1: nothing played for the set time (Advanced tab) -> AIMP, Voicemeeter and the devices go back
    // to the rates from before the plugin changed them; the next track switches again
    void CheckIdle(RateController& rc) {
        // Only atomics here: the main thread may be busy closing AIMP (it must never be waited for then)
        int secs = idleSecs_;
        if (quit_ || terminating_ || selfRestart_ || !idleOn_ || playing_) {
            idleSince_ = 0;
            return;
        }
        if (!idleSince_) {
            idleSince_ = NowMs();
            return;
        }
        if (NowMs() - idleSince_ < (int64_t)secs * 1000) return;
        idleSince_ = 0;
        bool legacy = false, prefs = false, playing = false;
        uint32_t aimpNow = 0;
        OnMain([&] {
            legacy = cfg.legacyRestart;
            playing = player && player->GetState() == AIMP_PLAYER_STATE_PLAYING;
            aimpNow = lastAimpRate_;
            prefs = plat::LiveRate::PreferencesOpen() || plat::LiveRate::Running();
        }, true);
        if (quit_ || terminating_ || playing) return;
        Log(AR_T("Nothing played for ") + Num(secs) + AR_T(" s - back to the rates from before the plugin changed them"));
        RestoreStart(rc, aimpNow, legacy, prefs);
    }

    // Worker, 2.8.1: the plugin was switched off (page, menu, hotkey) -> back to the rates from before at once;
    // a playing track continues at the same position
    void RestoreAfterDisable(RateController& rc) {
        if (!rc.HasChanges() && !aimpChangedByPlugin_) return;
        bool playing = false, legacy = false, prefs = false;
        uint32_t aimpNow = 0;
        double pos = 0;
        Ptr<IAIMPPlaylistItem> item;
        tstring file;
        OnMain([&] {
            legacy = cfg.legacyRestart;
            aimpNow = lastAimpRate_;
            prefs = plat::LiveRate::PreferencesOpen() || plat::LiveRate::Running();
            playing = player && player->GetState() == AIMP_PLAYER_STATE_PLAYING;
#ifndef _WIN32
            playing = false;  // Linux: PipeWire only follows AIMP's own rate - releasing it needs no stop
#endif
            if (!playing) return;
            player->GetPosition(&pos);
            player->GetPlaylistItem(item.Out());
            file = CurrentFile();
            player->Stop();
        }, true);
        Log(AR_T("Plugin switched off - back to the rates from before the plugin changed them"));
        RestoreStart(rc, aimpNow, legacy, prefs);
        if (playing && !quit_) {
            IAIMPPlaylistItem* it = item.Get();
            float offset = pos > 1.0 ? (float)pos : 0.0f;
            OnMain([this, it, file, offset] { PlayAt(it, file, offset, AIMP_SERVICE_PLAYER_FLAGS_PLAY_WITHOUT_ADDING_TO_PLAYLIST); }, true);
        }
    }

    // Worker: AIMP (without restart), Voicemeeter and the devices back to the rates from before the plugin
    void RestoreStart(RateController& rc, uint32_t aimpNow, bool legacy, bool prefs) {
        applying_ = true;
        // AIMP first: with Voicemeeter Virtual ASIO, AIMP and Voicemeeter's engine have to match again
        if (aimpChangedByPlugin_ && aimpStartRate_ && aimpNow != aimpStartRate_ && !legacy && !prefs) {
            plat::LiveRate::Result lr = SwitchAimpLive({aimpStartRate_});
            if (lr.ok) Log(AR_T("  AIMP: ") + AimpRateLabel(aimpNow) + AR_T(" -> ") + AimpRateLabel(aimpStartRate_) +
                           AR_T(" without restart (") + Num(lr.ms) + AR_T(" ms)"));
            else Log(AR_T("  AIMP's rate stays at ") + AimpRateLabel(lr.got ? lr.got : aimpNow) + AR_T(": ") + lr.why);
        } else if (aimpChangedByPlugin_ && aimpStartRate_ && aimpNow != aimpStartRate_ && !legacy && prefs) {
            Log(AR_T("  AIMP's preferences are open - AIMP's rate goes back to ") + AimpRateLabel(aimpStartRate_) +
                AR_T(" when they are closed"));
            restoreWhenClosed_ = true;  // aimpChangedByPlugin_ stays: RestoreAfterDisable comes back for AIMP's rate
        }
        if (!restoreWhenClosed_) aimpChangedByPlugin_ = false;
        rc.Shutdown(true);
        lastApplyEnd_ = NowMs();
        applying_ = false;
        lastFile_.clear();
        vmWatch_ = false;
        OnMain([this] {
            handledFile_.clear();  // the next play (also of a paused track) switches again
            stats.Update([](Stats& s) {
                s.deviceRate = 0;
                s.note = AR_T("idle - back to the rates from before");
            });
            if (onStatsChanged) onStatsChanged();
        }, false);
    }

    static tstring RateList(const std::vector<uint32_t>& l) {
        tstring r;
        for (uint32_t v : l) r += (r.empty() ? AR_T("") : AR_T(", ")) + Num(v);
        return r;
    }

    // Worker: AIMP's own rate without restart (win/ or linux/LiveRate.h runs on the main thread, the worker waits)
    plat::LiveRate::Result SwitchAimpLive(const std::vector<uint32_t>& wanted, uint32_t* actualOut = nullptr) {
        struct Wait {
            std::mutex m;
            std::condition_variable cv;
            bool done = false;
            plat::LiveRate::Result r;
            uint32_t actual = 0;
        };
        // 2.8.1: the window of the switch before may still be closing in the background - wait for it
        for (int i = 0; i < 100 && !quit_; i++) {
            bool running = false;
            OnMain([&running] { running = plat::LiveRate::Running(); }, true);
            if (!running) break;
            SleepMs(10);
        }
        auto w = std::make_shared<Wait>();
        OnMain([this, w, wanted] {
            plat::LiveRate::Get().Start(wanted, [this] { return aimpSync.LiveAimpRate(); },
                                       [this, w](const plat::LiveRate::Result& r) {
                                           if (r.got) lastAimpRate_ = r.got;  // the plugin's own change (see Tick)
                                           uint32_t act = r.got == kAimpAutoRate ? ActualAimpOutputRate(player.Get()) : 0;
                                           std::lock_guard<std::mutex> l(w->m);
                                           w->r = r;
                                           w->actual = act;
                                           w->done = true;
                                           w->cv.notify_all();
                                       });
        }, true);
        std::unique_lock<std::mutex> l(w->m);
        for (int64_t until = NowMs() + 15000; !w->done && !quit_ && NowMs() < until;)
            w->cv.wait_for(l, std::chrono::milliseconds(100));
        if (!w->done) {
            plat::LiveRate::Result r;
            r.why = quit_ ? AR_T("AIMP is closing") : AR_T("no answer");
            return r;
        }
        if (actualOut && w->actual) *actualOut = w->actual;
        return w->r;
    }

    // Worker, every 2 s while AIMP plays into Voicemeeter: did someone change A1-A5 or the engine rate?
    void CheckVoicemeeterChanged() {
#ifdef _WIN32
        auto& vm = win::Voicemeeter::Get();
        if (!vm.Running()) return;  // closed: handled when it comes back (waitForVm_) or with the next track
        tstring buses;
        for (auto& b : vm.BusDevices(true)) buses += Num(b.first) + AR_T("=") + b.second + AR_T(";");
        uint32_t sr = vmRate_ ? vm.PreferredRate() : 0;
        if (buses == vmBuses_ && sr == vmRate_) return;
        tstring what = buses != vmBuses_ ? tstring(AR_T("Voicemeeter output device")) : AR_T("Voicemeeter engine rate ") + Khz(sr);
        vmBuses_ = buses;
        vmRate_ = sr;
        vmWatch_ = false;  // until the check is done
        OnMain([this, what] { OutputChanged(what); }, false);
#endif
    }

    // Worker, Linux: has another PipeWire output been chosen as default (desktop sound settings)? Reported to the main
    // thread like a Windows device change (Tick)
    void CheckPipeWireDefault() {
#ifndef _WIN32
        tstring now = lnx::DefaultSinkName();
        if (now.empty() || now == pwSink_) return;
        bool first = pwSink_.empty();
        pwSink_ = now;
        if (first) return;
        winWhat_ = 11;
        winChangedAt_ = NowMs();
#endif
    }

    // Worker: Voicemeeter was not running for the current track - has it been started meanwhile?
    void CheckVoicemeeterStarted() {
#ifdef _WIN32
        if (!win::Voicemeeter::Get().Running()) return;
        waitForVm_ = false;
        lastFile_.clear();  // the same track again is not a switch "without effect" now
        Log(AR_T("Voicemeeter is running now - switching for the current track"));
        OnMain([this] { RecheckSamePlayback(); }, false);
#endif
    }

    void Run() {
#ifdef _WIN32
        // STA, because ASIO drivers are apartment-threaded COM objects without marshalling
        HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
#endif
        RateController rc;
#ifdef _WIN32
        win::DeviceWatcher watcher(&winChangedAt_, &winWhat_);
        if (!watcher.Start()) Log(AR_T("Windows does not report device changes - only AIMP's own output is watched"));
#endif
        for (;;) {
            Job j;
            {
                std::unique_lock<std::mutex> l(m_);
                auto ready = [&] { return quit_ || has_ || restoreReq_; };
                // 2.8.1: while something is changed, the worker looks once a second whether AIMP plays (idle restore)
                bool idleWatch = idleOn_ && !terminating_ && !selfRestart_ && (rc.HasChanges() || aimpChangedByPlugin_);
                int vmEvery = waitForVm_ ? 3000 : vmWatch_ ? 2000 : (pwWatch_ && playing_) ? 3000 : 0;
                if (!vmEvery && !idleWatch) cv_.wait(l, ready);
                else if (!cv_.wait_for(l, std::chrono::milliseconds(idleWatch ? 1000 : vmEvery), ready)) {
                    l.unlock();
                    if (idleWatch) CheckIdle(rc);
                    if (vmEvery && NowMs() - lastVmCheck_ >= vmEvery - 50) {
                        lastVmCheck_ = NowMs();
                        if (waitForVm_) CheckVoicemeeterStarted();
                        else if (vmWatch_) CheckVoicemeeterChanged();
                        else CheckPipeWireDefault();
                    }
                    continue;
                }
                if (quit_) break;
                if (restoreReq_ && !has_) {  // 2.8.1: the plugin was switched off
                    restoreReq_ = false;
                    l.unlock();
                    RestoreAfterDisable(rc);
                    continue;
                }
                restoreReq_ = false;  // switched on again meanwhile: the new job decides
                j = std::move(job_);
                job_ = Job();
                has_ = false;
            }
            Handle(j, rc);
            if (!quit_) OnMain([this] { if (onStatsChanged) onStatsChanged(); }, false);
        }
        rc.SetConfig(shutdownCfg_, Timing::For(hw, shutdownCfg_.autoTiming, shutdownCfg_.settleMs));
        // The main thread waits in Stop() meanwhile, so the settings file can be written from here.
        // No track was handled since a restart by the plugin (e.g. the plugin was disabled meanwhile, or the
        // bit-perfect restart came from disabling it): the original rates of the previous AIMP are still in
        // the settings file - take them over now, so they are restored (or handed on to the next restart).
        if (!sessionLoaded_) {
            sessionLoaded_ = true;
            rc.LoadSession(aimpSync.resume.time != 0);
        }
        // Closed by the plugin for a new rate: keep the devices at that rate, remember the originals.
        if (selfRestart_) rc.SaveSession();
        else rc.Shutdown();
#ifdef _WIN32
        watcher.Stop();
        win::Voicemeeter::Get().Shutdown();
        if (SUCCEEDED(co)) CoUninitialize();
#endif
        done_ = true;
    }

public:
    void Start() {
        hw = Hardware::Detect();
        Timing tm = Timing::For(hw, cfg.autoTiming, cfg.settleMs);
        Log(AR_T("Hardware: ") + (hw.cpu.empty() ? tstring() : hw.cpu + AR_T(", ")) + hw.Describe() + AR_T(" -> ") +
            hw.SpeedName() + AR_T(" timing profile (settle ") + Num(tm.settleMs) + AR_T(" ms)"));
        stats.Update([&](Stats& s) {
            s.hardwareText = hw.Describe() + AR_T(" -> ") + hw.SpeedName() + AR_T(" profile, ") + Num(tm.settleMs) +
                             AR_T(" ms settle time");
        });
        worker_ = std::thread([this] { Run(); });
    }

    // ---- Update: AIMP installs the downloaded .aimppack after the user confirmed it. The running plugin
    // stays loaded, so it notices the new files on disk itself and restarts AIMP to load them.
    struct FileStamp {
        long long size = -1, time = 0, id = 0;
        bool operator!=(const FileStamp& o) const { return size != o.size || time != o.time || id != o.id; }
    };
    static FileStamp Stamp(const tstring& path) {
        FileStamp f;
#ifdef _WIN32
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) {
            f.size = ((long long)a.nFileSizeHigh << 32) | a.nFileSizeLow;
            f.time = ((long long)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
        }
#else
        struct stat st;
        if (stat(path.c_str(), &st) == 0) {
            f.size = (long long)st.st_size;
            f.time = (long long)st.st_mtime;
            f.id = (long long)st.st_ino;  // the new .so usually replaces the file (new inode)
        }
#endif
        return f;
    }
    static tstring PluginFile() {
#ifdef _WIN32
        return win::ModulePath(win::ThisModule());
#else
        Dl_info info;
        if (dladdr((void*)&Engine::Stamp, &info) && info.dli_fname) return info.dli_fname;
        return tstring();
#endif
    }

public:
    void WatchForUpdate() {
        if (watcher_.joinable()) return;  // already watching
        tstring path = PluginFile();
        if (path.empty()) return;
        FileStamp before = Stamp(path);
        Log(AR_T("Update: waiting for AIMP to install the new version (") + path + AR_T(")"));
        watchStop_ = false;
        watcher_ = std::thread([this, path, before] {
            int64_t end = NowMs() + 30 * 60 * 1000;  // give up after 30 minutes (installation cancelled)
            while (!watchStop_ && NowMs() < end) {
                for (int i = 0; i < 10 && !watchStop_; i++) SleepMs(100);
                if (watchStop_) return;
                if (Stamp(path) != before) {
                    SleepMs(1500);  // let AIMP finish writing all files of the package
                    if (!watchStop_) OnMain([this] { RestartForUpdate(); }, false);
                    return;
                }
            }
        });
    }

    // Main thread: continue the current track after the restart, keep the current rates, restart AIMP
    void RestartForUpdate() {
        tstring file;
        double pos = 0;
        if (player && player->GetState() == AIMP_PLAYER_STATE_PLAYING) {
            file = CurrentFile();
            player->GetPosition(&pos);
        }
        if (!file.empty() && !aimpSync.profileDir.empty()) {
            ResumeInfo r;
            r.file = file;
            r.position = pos;
            r.rate = 0;
            r.time = (long long)time(nullptr);
            aimpSync.SaveResume(r);
        }
        Log(AR_T("Update installed - restarting AIMP to load the new version"));
        updater.Installed();
        selfRestart_ = true;  // keep the rates; the new version takes the session over
        auto sd = Service<IAIMPServiceShutdown>(IID_IAIMPServiceShutdown);
        auto none = MakeString(tstring());
        if (!sd || Failed(sd->Restart(none.Get()))) {
            selfRestart_ = false;
            Log(AR_T("AIMP could not restart itself - please restart AIMP to finish the update"));
        }
    }

    // Main thread: restarts AIMP so the bit-perfect settings it only reads at start-up take effect
    // (Output tab -> "Restart AIMP now"). The track continues at the same position.
    void RestartForSettings() {
        tstring file;
        double pos = 0;
        if (player && player->GetState() == AIMP_PLAYER_STATE_PLAYING) {
            file = CurrentFile();
            player->GetPosition(&pos);
        }
        if (!RestartAimpForRate(file, pos, 0, cfg.seamlessRestart)) {
            Log(AR_T("AIMP could not be restarted - the bit-perfect settings follow with the next start"));
            return;
        }
        selfRestart_ = true;  // keep the current rates; the new AIMP takes the session over
        auto sd = Service<IAIMPServiceShutdown>(IID_IAIMPServiceShutdown);
        if (!sd || Failed(sd->Shutdown(AIMP_SERVICE_SHUTDOWN_FLAGS_CLOSE_APP | AIMP_SERVICE_SHUTDOWN_FLAGS_NO_CONFIRM)))
            Log(AR_T("AIMP could not be closed"));
    }

    // Main thread, while AIMP closes: settings AIMP only reads at start-up are written into AIMP.ini
    // once it has closed (AIMP writes its own values first), unless a restart helper does it already
    void PatchAimpIniAtExit() {
#ifdef _WIN32
        if (patchesHandedOver_ || aimpSync.profileDir.empty()) return;
        auto p = bitPerfect.Pending(cfg);
        if (p.empty()) return;
        if (win::LaunchRestartHelper(0, aimpSync.profileDir + AR_T("AIMP.ini"), tstring(), false, true, BpPatchText(p), AR_T("-")))
            Log(AR_T("Bit-perfect mode: AIMP.ini is changed after AIMP has closed"));
#else
        if (patchesHandedOver_ || aimpSync.profileDir.empty()) return;
        auto p = bitPerfect.Pending(cfg);
        if (p.empty()) return;
        if (lnx::LaunchRestartHelper(0, aimpSync.profileDir + AR_T("AIMP.ini"), tstring(), BpPatchText(p), false))
            Log(AR_T("Bit-perfect mode: AIMP.ini is changed after AIMP has closed"));
#endif
    }

private:
    void StopWatcher() {
        watchStop_ = true;
        if (watcher_.joinable()) watcher_.join();
    }

public:
    // true = worker finished cleanly; false = still hanging (then deliberately not freed)
    bool Stop() {
        StopWatcher();
        {
            std::lock_guard<std::mutex> l(m_);
            shutdownCfg_ = cfg;
            quit_ = true;
            cv_.notify_all();
        }
        for (int i = 0; i < 160 && !done_; i++) SleepMs(50);  // max. 8 s (restoring incl. Voicemeeter restart)
        if (done_) worker_.join();
        else worker_.detach();
        return done_;
    }

    // Runs f on the main thread later (e.g. a dialog that must not block the current event)
    void Later(std::function<void()> f) { OnMain(std::move(f), false); }

    // Main thread, after AIMP_MSG_EVENT_LOADED: continue the track after a restart by the plugin
    void ResumeAfterRestart() {
        const ResumeInfo& r = aimpSync.resume;
        if (r.file.empty() || resumed_) return;
        resumed_ = true;
        Log(AR_T("Continuing after restart: ") + r.file + AR_T(" at ") + Num((long long)r.position) + AR_T(" s"));
        restartFile_ = r.file;
        DWORD flags = AIMP_SERVICE_PLAYER_FLAGS_PLAY_FROM_PLAYLIST | AIMP_SERVICE_PLAYER_FLAGS_PLAY_FROM_PLAYLIST_CAN_ADD;
        if (Failed(PlayAt(nullptr, r.file, (float)r.position, flags))) Log(AR_T("Continuing failed"));
    }

    // Main thread: plays a playlist item (or else a file) from the given position. AIMP 5.40+ starts
    // there directly (IAIMPServicePlayer2); AIMP 4 starts at the beginning and then seeks.
    HRESULT PlayAt(IAIMPPlaylistItem* item, const tstring& file, float offset, DWORD flags) {
        Ptr<IAIMPServicePlayer2> p2;
        if (offset > 0) player->QueryInterface(IID_IAIMPServicePlayer2, p2.OutV());
        auto s = MakeString(file);
        HRESULT hr = E_FAIL;
        if (item) hr = p2 ? p2->Play2(item, offset, 0) : player->Play2(item);
        else if (s) hr = p2 ? p2->Play4(s.Get(), offset, flags) : player->Play4(s.Get(), flags);
        // AIMP 4 opens the track asynchronously: seek now if possible, otherwise at the stream start
        if (Succeeded(hr) && !p2 && offset > 0) pendingSeek_ = Failed(player->SetPosition(offset)) ? offset : 0;
        return hr;
    }

    // Main thread: seek that PlayAt could not do yet (AIMP 4). finalTry = give up if it fails again.
    void ApplyPendingSeek(bool finalTry) {
        if (pendingSeek_ <= 0) return;
        double pos = pendingSeek_;
        if (Succeeded(player->SetPosition(pos))) pendingSeek_ = 0;
        else if (finalTry) {
            pendingSeek_ = 0;
            Log(AR_T("Could not continue at ") + Num((long long)pos) + AR_T(" s"));
        }
    }

    // Main thread: playback state changed. A track that AIMP loaded without playing it (e.g. the last
    // track restored paused at start-up) is handled as soon as playback really starts.
    // Also covers the track AIMP restores at start-up: it is loaded before the plugin receives any
    // events, so there is no stream start for it - the first "playing" checks it instead.
    // Main thread: the settings changed (start, settings page, menu, hotkey) - what the worker needs of them
    void ConfigChanged() {
        idleOn_ = cfg.enabled && cfg.idleRestore;
        idleSecs_ = cfg.idleSeconds;
        configDirty_ = true;
    }
    void OnTerminating() { terminating_ = true; }

    void OnPlayerState(int state) {
        playing_ = state == AIMP_PLAYER_STATE_PLAYING;
        if (state == AIMP_PLAYER_STATE_STOPPED && preArmed_) {
            bool atEnd = NowMs() >= preEndAt_ - 700;  // not a stop by the user shortly before the end
            Ptr<IAIMPPlaylistItem> next = preItem_;
            Disarm();
            if (atEnd && cfg.enabled && next) QueuePreStart(next.Get());
            return;
        }
        if (state != AIMP_PLAYER_STATE_PLAYING) return;
        if (player) ApplyPendingSeek(true);
        if (waitingForPlay_ || CurrentFile() != handledFile_) {
            waitingForPlay_ = false;
            OnStreamStart();
        }
    }

    // Main thread: checks the playing track again without counting it as a new track
    void RecheckSamePlayback() {
        handledFile_.clear();
        if (!player || player->GetState() != AIMP_PLAYER_STATE_PLAYING) return;  // done when playback starts
        restartFile_ = CurrentFile();
        OnStreamStart();
    }

    // Main thread: checks the playing track again (e.g. after the plugin was enabled). Anything may have changed
    // meanwhile (e.g. Voicemeeter's engine rate while the plugin was off): compared like after an output change.
    void Recheck() {
        handledFile_.clear();
        if (!player || player->GetState() != AIMP_PLAYER_STATE_PLAYING) return;
        pendingOutputChange_ = true;
        OnStreamStart();
        pendingOutputChange_ = false;
    }

    tstring CurrentFile() {
        Ptr<IAIMPFileInfo> info;
        Ptr<IAIMPString> s;
        if (!player || Failed(player->GetInfo(info.Out())) || !info) return tstring();
        if (Succeeded(info->GetValueAsObject(AIMP_FILEINFO_PROPID_FILENAME, IID_IAIMPString, s.OutV())) && s)
            return FromString(s.Get());
        return tstring();
    }

    // Internet radio and other streams (http://, https://, mms:// ...): never switched. Switching stops and
    // restarts playback - for a live stream that means reconnecting, and with the legacy restart a whole
    // AIMP restart on every station change. A local file has no scheme (Windows "C:\...", Linux "/..."),
    // a file:// URL counts as local. AIMP's own check (IsURL) is asked as well.
    static bool IsStream(const tstring& file) {
        size_t colon = file.find(AR_T("://"));
        if (colon != tstring::npos && colon >= 2) {
            bool scheme = true;
            for (size_t i = 0; i < colon; i++) {
                TChar c = file[i];
                scheme = scheme && ((c >= AR_T('a') && c <= AR_T('z')) || (c >= AR_T('A') && c <= AR_T('Z')) ||
                                    (i > 0 && ((c >= AR_T('0') && c <= AR_T('9')) || c == AR_T('+') || c == AR_T('-') || c == AR_T('.'))));
            }
            if (scheme) return !EqualsI(file.substr(0, colon), AR_T("file"));
        }
        auto uri = Service<IAIMPServiceFileURI>(IID_IAIMPServiceFileURI);
        auto s = MakeString(file);
        return uri && s && uri->IsURL(s.Get()) == S_OK;
    }

    // "http://host:port/path?key" -> "http://host:port" (the log never shows paths or listening keys)
    static tstring StreamHost(const tstring& url) {
        size_t start = url.find(AR_T("://"));
        if (start == tstring::npos) return tstring(AR_T("?"));
        size_t end = url.find_first_of(AR_T("/?#"), start + 3);
        tstring host = url.substr(0, end);
        size_t at = host.find(AR_T('@'), start + 3);  // user:password@host
        if (at != tstring::npos) host = host.substr(0, start + 3) + host.substr(at + 1);
        return host;
    }

    // Main thread: AIMP started a new stream
    void OnStreamStart() {
        if (player) playing_ = player->GetState() == AIMP_PLAYER_STATE_PLAYING;
        if (player) ApplyPendingSeek(false);
        if (preArmed_) Disarm();  // another track started (e.g. clicked by the user): AIMP plays on as usual
        if (!cfg.enabled || !player) return;
        // Only act while AIMP is really playing: switching restarts playback, which must never start
        // music that the user had paused or stopped.
        if (player->GetState() != AIMP_PLAYER_STATE_PLAYING) {
            waitingForPlay_ = true;
            return;
        }
        waitingForPlay_ = false;
        Ptr<IAIMPFileInfo> info;
        if (Failed(player->GetInfo(info.Out())) || !info) return;
        Job j;
        j.startedMs = NowMs();
        INT32 v = 0;
        if (Succeeded(info->GetValueAsInt32(AIMP_FILEINFO_PROPID_SAMPLERATE, &v)) && v > 0) j.track.rate = (uint32_t)v;
        if (!j.track.rate) return;
        if (Succeeded(info->GetValueAsInt32(AIMP_FILEINFO_PROPID_BITDEPTH, &v)) && v > 0) j.track.bits = (uint32_t)v;
        if (Succeeded(info->GetValueAsInt32(AIMP_FILEINFO_PROPID_CHANNELS, &v)) && v > 0) j.track.channels = (uint32_t)v;
        Ptr<IAIMPString> s;
        if (Succeeded(info->GetValueAsObject(AIMP_FILEINFO_PROPID_CODEC, IID_IAIMPString, s.OutV())) && s)
            j.track.codec = FromString(s.Get());
        if (Succeeded(info->GetValueAsObject(AIMP_FILEINFO_PROPID_FILENAME, IID_IAIMPString, s.OutV())) && s)
            j.file = FromString(s.Get());
        j.track.aimpOutput = AimpOutput();
        j.track.lossy = IsLossy(j.track.codec, j.file);
        bool recheck = !restartFile_.empty() && restartFile_ == j.file;  // the plugin checks the same track again
        if (recheck) FlushTiming(j.startedMs);  // the plugin's restart of the track is playing
        if (j.file != handledFile_ && !recheck) outputRechecks_ = 0;  // a new track
        lastOutput_ = j.track.aimpOutput;
        j.outputChange = pendingOutputChange_;
        pendingOutputChange_ = false;
        if (IsStream(j.file)) {
            bool same = j.file == handledFile_ || recheck;  // e.g. playback paused and continued
            handledFile_ = j.file;
            handledSkipped_ = true;
            restartFile_.clear();
            ++gen_;  // a job for the track before is not switched any more
            stats.Update([&](Stats& st) {
                if (!same) {
                    st.tracks++;
                    st.skipped++;
                }
                st.trackRate = j.track.rate;
                st.trackBits = j.track.bits;
                st.trackChannels = j.track.channels;
                st.trackCodec = j.track.codec;
                st.aimpOutput = j.track.aimpOutput;
                st.note = AR_T("internet stream - not switched");
            });
            if (!same)
                Log(AR_T("Track ") + Khz(j.track.rate) + AR_T(" | internet stream (") + StreamHost(j.file) +
                    AR_T(") - not switched"));
            if (onStatsChanged) onStatsChanged();
            return;
        }
        player->GetPlaylistItem(j.item.Out());
        // Exceptions (General tab): lossy formats, folders and playlists - the output stays as it is
        tstring why;
        if (cfg.skipLossy && j.track.lossy) why = AR_T("lossy format");
        else {
            tstring entry = MatchSkipList(cfg.skipList, j.file, PlaylistName(j.item.Get()));
            if (!entry.empty()) why = AR_T("exception list (") + entry + AR_T(")");
        }
        if (!why.empty()) {
            bool same = j.file == handledFile_ || recheck;
            handledFile_ = j.file;
            handledSkipped_ = true;
            restartFile_.clear();
            ++gen_;
            stats.Update([&](Stats& st) {
                if (!same) {
                    st.tracks++;
                    st.skipped++;
                    st.rates[j.track.rate]++;
                }
                st.trackRate = j.track.rate;
                st.trackBits = j.track.bits;
                st.trackChannels = j.track.channels;
                st.trackCodec = j.track.codec;
                st.aimpOutput = j.track.aimpOutput;
                st.trackFile = j.file;
                st.exception = why;
                st.note = AR_T("not switched: ") + why;
            });
            if (!same)
                Log(AR_T("Track ") + Khz(j.track.rate) + (j.track.codec.empty() ? tstring() : AR_T(" | ") + j.track.codec) +
                    AR_T(" | not switched: ") + why);
            if (onStatsChanged) onStatsChanged();
            return;
        }
        handledFile_ = j.file;
        handledSkipped_ = false;
        j.cfg = cfg;
        j.gen = ++gen_;
        j.selfRestart = !restartFile_.empty() && restartFile_ == j.file;
        restartFile_.clear();
        stats.Update([&](Stats& st) {
            if (!j.selfRestart) {
                st.tracks++;
                st.rates[j.track.rate]++;
            }
            st.trackRate = j.track.rate;
            st.trackBits = j.track.bits;
            st.trackChannels = j.track.channels;
            st.trackCodec = j.track.codec;
            st.aimpOutput = j.track.aimpOutput;
            st.trackFile = j.file;
            st.exception.clear();
        });
        std::lock_guard<std::mutex> l(m_);
        job_ = std::move(j);  // drop an older job that was not handled yet
        has_ = true;
        cv_.notify_one();
    }

    // Main thread: the playlist the item plays from ("" if none)
    static tstring PlaylistName(IAIMPPlaylistItem* item) {
        if (!item) return tstring();
        Ptr<IAIMPPlaylist> pl;
        Ptr<IAIMPPropertyList> props;
        Ptr<IAIMPString> s;
        if (Failed(item->GetValueAsObject(AIMP_PLAYLISTITEM_PROPID_PLAYLIST, IID_IAIMPPlaylist, pl.OutV())) || !pl ||
            Failed(pl->QueryInterface(IID_IAIMPPropertyList, props.OutV())) || !props ||
            Failed(props->GetValueAsObject(AIMP_PLAYLIST_PROPID_NAME, IID_IAIMPString, s.OutV())) || !s)
            return tstring();
        return FromString(s.Get());
    }

    // ---- B5: an output changed while a track plays (main thread)

    // Once a second while AIMP plays (AIMP_MSG_EVENT_PLAYER_UPDATE_POSITION): AIMP's output or its own rate,
    // Windows' devices (reported by DeviceWatcher) - something new is checked like a new track
    // ---- P6 (2.8.1, main thread): switch before the next track starts
    Ptr<IAIMPPropertyList> PlayerProps() {
        Ptr<IAIMPPropertyList> pl;
        if (player) player->QueryInterface(IID_IAIMPPropertyList, pl.OutV());
        return pl;
    }

    void Disarm() {
        preArmed_ = false;
        preItem_.Reset();
        auto pl = PlayerProps();
        if (pl) pl->SetValueAsInt32(AIMP_PLAYER_PROPID_STOP_AFTER_TRACK, 0);
    }

    // AIMP's crossfade for automatic track changes in ms (0 = off or unknown): cross-mixing on (AIMP's switch
    // "Cross-Mixing: on / off"), fading for automatic track changes on and a crossfade time set
    int CrossfadeMs(IAIMPPropertyList* pl) {
        INT32 on = 0, ms = 0;
        auto disp = Service<IAIMPServiceMessageDispatcher>(IID_IAIMPServiceMessageDispatcher);
        int mix = 0;
        if (!disp || Failed(disp->Send(AIMP_MSG_PROPERTY_CROSSMIXING, AIMP_MSG_PROPVALUE_GET, &mix)) || !mix) return 0;
        if (!pl || Failed(pl->GetValueAsInt32(AIMP_PLAYER_PROPID_AUTOSWITCHING, &on)) || !on) return 0;
        if (Failed(pl->GetValueAsInt32(AIMP_PLAYER_PROPID_AUTOSWITCHING_CROSSFADE, &ms))) return 0;
        return ms > 0 ? ms : 0;
    }

    // About a second before the end: does the next track need another rate? Then AIMP stops after this one.
    void PreSwitchCheck() {
        if (!cfg.preSwitch || cfg.legacyRestart || preArmed_ || handledSkipped_) return;
        double dur = 0, pos = 0;
        if (Failed(player->GetDuration(&dur)) || Failed(player->GetPosition(&pos)) || dur <= 0) return;
        double left = dur - pos;
        auto pl = PlayerProps();
        // AIMP's crossfade for automatic track changes starts the next track that much earlier: look before it
        // begins. AIMP then ends this track without mixing it into the next one (only for a change of rate)
        double cross = CrossfadeMs(pl.Get()) / 1000.0;
        double before = left - cross;  // time until AIMP would start the next track
        if (before > 2.5 || before < 0.3) return;
        INT32 stopAfter = 0;
        if (!pl || Failed(pl->GetValueAsInt32(AIMP_PLAYER_PROPID_STOP_AFTER_TRACK, &stopAfter)) || stopAfter) return;  // the user's own
        auto q = Service<IAIMPServicePlaybackQueue>(IID_IAIMPServicePlaybackQueue);
        Ptr<IAIMPPlaybackQueueItem> qi;
        Ptr<IAIMPPlaylistItem> it;
        Ptr<IAIMPFileInfo> fi;
        if (!q || Failed(q->GetNextTrack(qi.Out())) || !qi ||
            Failed(qi->GetValueAsObject(AIMP_PLAYBACKQUEUEITEM_PROPID_PLAYLISTITEM, IID_IAIMPPlaylistItem, it.OutV())) || !it ||
            Failed(it->GetValueAsObject(AIMP_PLAYLISTITEM_PROPID_FILEINFO, IID_IAIMPFileInfo, fi.OutV())) || !fi)
            return;
        INT32 next = 0, cur = 0;
        fi->GetValueAsInt32(AIMP_FILEINFO_PROPID_SAMPLERATE, &next);
        Ptr<IAIMPFileInfo> ci;
        if (Succeeded(player->GetInfo(ci.Out())) && ci) ci->GetValueAsInt32(AIMP_FILEINFO_PROPID_SAMPLERATE, &cur);
        if (next <= 0 || cur <= 0 || next == cur) return;
        uint32_t curLim = LimitRate((uint32_t)cur, cfg.maxRate);
        uint32_t nextLim = LimitRate((uint32_t)next, cfg.maxRate);
        bool curLimited = curLim != (uint32_t)cur;
        bool nextLimited = nextLim != (uint32_t)next;
        if (curLimited && nextLimited && curLim == nextLim) return;  // e.g. 192 -> 384 kHz with 96 kHz limit: stays at 96 kHz
        bool vmOutput = ContainsI(lastOutput_, AR_T("voicemeeter")) || ContainsI(lastOutput_, AR_T("vb-audio"));
        if (!cfg.legacyDirectRate && lastAimpRate_ == kAimpAutoRate && !curLimited && !nextLimited &&
            !cfg.skipLossy && cfg.skipList.empty() && !stats.Snapshot().vmChain && !vmOutput) return;  // AIMP native Auto switches directly
        Ptr<IAIMPString> s;
        tstring file, codec;
        if (Succeeded(fi->GetValueAsObject(AIMP_FILEINFO_PROPID_FILENAME, IID_IAIMPString, s.OutV())) && s) file = FromString(s.Get());
        if (Succeeded(fi->GetValueAsObject(AIMP_FILEINFO_PROPID_CODEC, IID_IAIMPString, s.OutV())) && s) codec = FromString(s.Get());
        if (file.empty() || IsStream(file)) return;
        if ((cfg.skipLossy && IsLossy(codec, file)) || !MatchSkipList(cfg.skipList, file, PlaylistName(it.Get())).empty()) return;
        if (Failed(pl->SetValueAsInt32(AIMP_PLAYER_PROPID_STOP_AFTER_TRACK, 1))) return;
        preArmed_ = true;
        preItem_ = it;
        preEndAt_ = NowMs() + (int64_t)(before * 1000);  // AIMP may stop where the crossfade would begin
        Log(AR_T("Next track ") + Khz((uint32_t)next) + AR_T(" - AIMP stops after this track, the plugin switches before the next one starts") +
            (cross > 0 ? AR_T(" (no crossfade into a track with another rate)") : AR_T("")));
    }

    // AIMP stopped at the end of the track: the next track is switched for and then started by the worker
    void QueuePreStart(IAIMPPlaylistItem* item) {
        Ptr<IAIMPFileInfo> fi;
        if (Failed(item->GetValueAsObject(AIMP_PLAYLISTITEM_PROPID_FILEINFO, IID_IAIMPFileInfo, fi.OutV())) || !fi) return;
        Job j;
        j.startedMs = NowMs();
        j.preStart = true;
        INT32 v = 0;
        if (Succeeded(fi->GetValueAsInt32(AIMP_FILEINFO_PROPID_SAMPLERATE, &v)) && v > 0) j.track.rate = (uint32_t)v;
        if (Succeeded(fi->GetValueAsInt32(AIMP_FILEINFO_PROPID_BITDEPTH, &v)) && v > 0) j.track.bits = (uint32_t)v;
        if (Succeeded(fi->GetValueAsInt32(AIMP_FILEINFO_PROPID_CHANNELS, &v)) && v > 0) j.track.channels = (uint32_t)v;
        Ptr<IAIMPString> s;
        if (Succeeded(fi->GetValueAsObject(AIMP_FILEINFO_PROPID_CODEC, IID_IAIMPString, s.OutV())) && s) j.track.codec = FromString(s.Get());
        if (Succeeded(fi->GetValueAsObject(AIMP_FILEINFO_PROPID_FILENAME, IID_IAIMPString, s.OutV())) && s) j.file = FromString(s.Get());
        if (!j.track.rate || j.file.empty()) return;
        item->AddRef();
        *j.item.Out() = item;
        j.track.aimpOutput = AimpOutput();
        j.track.lossy = IsLossy(j.track.codec, j.file);
        j.cfg = cfg;
        j.gen = ++gen_;
        handledFile_ = j.file;
        handledSkipped_ = false;
        restartFile_.clear();
        outputRechecks_ = 0;
        lastOutput_ = j.track.aimpOutput;
        stats.Update([&](Stats& st) {
            st.tracks++;
            st.rates[j.track.rate]++;
            st.trackRate = j.track.rate;
            st.trackBits = j.track.bits;
            st.trackChannels = j.track.channels;
            st.trackCodec = j.track.codec;
            st.aimpOutput = j.track.aimpOutput;
            st.trackFile = j.file;
            st.exception.clear();
        });
        std::lock_guard<std::mutex> l(m_);
        job_ = std::move(j);
        has_ = true;
        cv_.notify_one();
    }

    void Tick() {
        if (restoreWhenClosed_ && !plat::LiveRate::Running() && !plat::LiveRate::PreferencesOpen()) {
            restoreWhenClosed_ = false;
            if (!cfg.enabled) RequestRestore();  // switched on again meanwhile: the next track decides
        }
        if (!cfg.enabled || !player || player->GetState() != AIMP_PLAYER_STATE_PLAYING) return;
        if (handledFile_.empty() || handledSkipped_ || CurrentFile() != handledFile_) return;  // not handled (yet)
        PreSwitchCheck();
        tstring out = AimpOutput();
        if (!lastOutput_.empty() && !out.empty() && out != lastOutput_) {
            OutputChanged(AR_T("AIMP output ") + out);
            return;
        }
        if (livePending_ && !plat::LiveRate::Running() && !plat::LiveRate::PreferencesOpen()) {
            livePending_ = false;
            OutputChanged(AR_T("AIMP's preferences closed"));
            return;
        }
        if (plat::LiveRate::Running()) return;  // the plugin changes AIMP's rate right now
        uint32_t live = aimpSync.LiveAimpRate();
        if (lastAimpRate_ && live && live != lastAimpRate_) {
            lastAimpRate_ = live;
            OutputChanged(AR_T("AIMP's output rate ") + AimpRateLabel(live));
            return;
        }
        // Windows reports one change several times: wait until it is quiet for 0.7 s. Changes the plugin
        // made itself (while switching and up to 3 s after it) are not counted.
        int64_t at = winChangedAt_;
        if (!at || applying_ || NowMs() - at < 700) return;
        winChangedAt_ = 0;
        if (at - lastApplyEnd_ < 3000) return;
        int what = winWhat_;
        OutputChanged(what == 11 ? AR_T("PipeWire default output device")
                      : what == 1 ? AR_T("Windows default device")
                      : what == 2 ? AR_T("Windows default format")
                                  : AR_T("Windows audio device added or removed"));
    }

    // Checks the playing track again because an output changed (at most 3 times per track: a device that
    // keeps changing its format by itself must not start an endless loop)
    void OutputChanged(const tstring& what) {
        if (!cfg.enabled || !player || player->GetState() != AIMP_PLAYER_STATE_PLAYING) return;
        if (outputRechecks_ >= 3) {
            if (outputRechecks_++ == 3) Log(AR_T("Output changed again (") + what + AR_T(") - not checked again for this track"));
            return;
        }
        outputRechecks_++;
        Log(AR_T("Output changed (") + what + AR_T(") - checking the current track again"));
        pendingOutputChange_ = true;
        RecheckSamePlayback();
        pendingOutputChange_ = false;  // not playing: nothing was queued
    }

    // ---- F1: switches the plugin on or off (menu, hotkey, settings page); main thread
    void SetEnabled(bool on, const TChar* how) {
        if (cfg.enabled == on) return;
        cfg.enabled = on;
        cfg.Save();
        ConfigChanged();
        bitPerfect.Apply(cfg);
        Log(tstring(on ? AR_T("Plugin enabled") : AR_T("Plugin disabled")) + (how ? AR_T(" (") + tstring(how) + AR_T(")") : tstring()));
        if (on) Recheck();  // switch to the rate of the track that is playing now
        else RequestRestore();
        if (onEnabledChanged) onEnabledChanged();
    }

    // Main thread, 2.8.1: the plugin was switched off - whatever way - so the worker puts AIMP, Voicemeeter and the
    // devices back to the rates from before (as when AIMP closes, also without "restore when AIMP closes")
    void RequestRestore() {
        if (preArmed_) Disarm();
        ++gen_;  // a switch that is still queued is not done any more
        std::lock_guard<std::mutex> l(m_);
        has_ = false;
        job_ = Job();
        restoreReq_ = true;
        cv_.notify_one();
    }

    // ---- Counters are kept in the settings file, section [Statistics] (main thread)
    void LoadStats() {
        Ini& i = Ini::Get();
        const tstring sec = AR_T("Statistics");
        auto rd = [&](const TChar* n) { return (long)i.Int(sec, n, 0); };
        tstring rates = i.Str(sec, AR_T("Rates"));
        stats.Update([&](Stats& s) {
            s.tracks = rd(AR_T("Tracks"));
            s.switches = rd(AR_T("Switches"));
            s.skipped = rd(AR_T("Skipped"));
            s.failures = rd(AR_T("Failures"));
            s.vmRestarts = rd(AR_T("VoicemeeterRestarts"));
            s.aimpRestarts = rd(AR_T("AimpRestarts"));
            s.aimpLive = rd(AR_T("AimpRateChanges"));
            s.switchMsTotal = i.Int(sec, AR_T("SwitchMsTotal"), 0);
            for (auto& part : Split(rates, AR_T(';'))) {
                size_t eq = part.find(AR_T('='));
                if (eq == tstring::npos) continue;
                try {
                    long hz = std::stol(part.substr(0, eq)), n = std::stol(part.substr(eq + 1));
                    if (hz > 0 && n > 0) s.rates[(uint32_t)hz] = n;
                } catch (...) {  // damaged entry - ignore it
                }
            }
        });
    }

    void SaveStats() {
        Ini& i = Ini::Get();
        const tstring sec = AR_T("Statistics");
        Stats s = stats.Snapshot();
        i.Set(sec, AR_T("Tracks"), (long long)s.tracks);
        i.Set(sec, AR_T("Switches"), (long long)s.switches);
        i.Set(sec, AR_T("Skipped"), (long long)s.skipped);
        i.Set(sec, AR_T("Failures"), (long long)s.failures);
        i.Set(sec, AR_T("VoicemeeterRestarts"), (long long)s.vmRestarts);
        i.Set(sec, AR_T("AimpRestarts"), (long long)s.aimpRestarts);
        i.Set(sec, AR_T("AimpRateChanges"), (long long)s.aimpLive);
        i.Set(sec, AR_T("SwitchMsTotal"), (long long)s.switchMsTotal);
        tstring rates;
        for (auto& r : s.rates) rates += Num(r.first) + AR_T("=") + Num(r.second) + AR_T(";");
        i.Set(sec, AR_T("Rates"), rates);
        i.Save();
    }
};

}  // namespace ar
