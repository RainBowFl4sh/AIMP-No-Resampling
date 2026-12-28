// 2.9.0: AIMP's own output rate without an AIMP restart on Linux - the counterpart of win/LiveRate.h.
//
// AIMP for Linux plays every track with its own fixed rate (Preferences -> Sound Output -> Parameters) and
// offers plugins no way to change it. As on Windows, a new rate picked on that page is used at once when
// "Apply" is pressed, while the track keeps playing. So the plugin does exactly that, invisibly:
//   1. It opens AIMP's preferences (AIMP_MSG_CMD_OPTIONS) on the Sound Output page (Options\ActivePage = 0, the
//      user's page is put back afterwards). AIMP creates the window during that call; a GTK hook on "realize"
//      catches it before it is shown: the window is taken away from the window manager (override-redirect)
//      and gets an empty shape - it is never visible, has no taskbar entry and never takes the focus.
//   2. The rate list (component "cbFreq") gets GTK's keyboard focus and Up/Down keys; its text is read from
//      AIMP's control. The plugin picks the first wanted rate AIMP offers and selects it.
//   3. "Apply" (component "btnApply") gets a Space key. AIMP only accepts it in the window that is active on
//      the desktop, so for that moment AIMP's question "which window is active?" (gdk_screen_get_active_window,
//      imported by AIMP) is answered with the hidden window - the window of the program in front stays active.
//   4. AIMP's own setting (AIMPSoundOut\DeviceFreq) confirms the new rate; "Cancel" closes the window.
// Everything runs on AIMP's main thread, driven by a GLib timer. Linux only.
#pragma once
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "../AimpUtil.h"
#include "Gtk.h"
#include "apiMessages.h"

namespace ar {
namespace lnx {

class LiveRate {
public:
    // Sentinel for AIMP 6.00 RC 2+ "Auto *" entry (DeviceFreq = 0); matches kAimpAutoRate in AimpOutput.h
    static constexpr uint32_t kAutoRate = 1;

    struct Result {
        bool ok = false, busy = false, open = false;  // open: the user has AIMP's preferences open right now
        bool hasAuto = false;                         // true if AIMP's dropdown offered "Auto *"
        uint32_t got = 0;
        std::vector<uint32_t> list;  // AIMP's fixed Hz rates for the device (excluding "Auto *")
        tstring why;
        int64_t ms = 0;
        int64_t msPage = 0, msConfirmed = 0;
    };
    using Done = std::function<void(const Result&)>;

    static LiveRate& Get() {
        static LiveRate r;
        return r;
    }

    bool Busy() const { return state_ != kIdle; }
    static bool Running() { return Get().Busy(); }

    // AIMP for Linux with the GTK functions the plugin needs
    static bool Supported() { return gtk::Api::Get().ok; }

    // The user has AIMP's preferences on screen (then nothing is done until they are closed)
    static bool PreferencesOpen() {
        if (!Supported()) return false;
        gtk::Api& g = gtk::Api::Get();
        for (void* top : gtk::Toplevels()) {
            if (top == Get().dlg_ || !g.widget_get_visible(top)) continue;
            void* c = gtk::Control(top);
            if (c && gtk::FpcClass(c) == "TAIMPOptionsForm") return true;
        }
        return false;
    }

    void Start(const std::vector<uint32_t>& wanted, std::function<uint32_t()> readRate, Done done) {
        Result r;
        if (Busy()) { r.busy = true; r.why = "a switch is running already"; if (done) done(r); return; }
        if (!Supported()) { r.why = "AIMP's windows cannot be used (GTK 3 not found)"; if (done) done(r); return; }
        if (PreferencesOpen()) { r.open = true; r.why = "AIMP's preferences are open"; if (done) done(r); return; }
        wanted_ = wanted;
        readRate_ = std::move(readRate);
        done_ = std::move(done);
        res_ = Result();
        t0_ = phaseAt_ = NowMs();
        dlg_ = nullptr;
        list_ = nullptr;
        presses_ = 0;
        state_ = kOpen;
        timer_ = gtk::Api::Get().timeout_add(5, &LiveRate::TimerProc, nullptr);
    }

    // Finalize (the plugin is unloaded): stops a running switch at once, removes the timer and the GTK hook -
    // nothing of the plugin may be called by GTK afterwards
    void Cancel() {
        gtk::Api& g = gtk::Api::Get();
        if (Busy()) {
            done_ = nullptr;
            if (Alive()) Close();
            FinishNow();
        }
        if (timer_) g.source_remove(timer_);
        timer_ = 0;
        if (hookSet_) g.signal_remove_emission_hook(hookSignal_, hookId_);
        hookSet_ = false;
    }

    // "44100 Hz", "44 100 Hz", "192000 Гц" -> rate; 0 = no rate
    static uint32_t ParseRate(const std::string& s) {
        uint32_t v = 0;
        int digits = 0;
        bool started = false;
        for (size_t i = 0; i < s.size(); i++) {
            unsigned char c = (unsigned char)s[i];
            if (c >= '0' && c <= '9') {
                v = v * 10 + (uint32_t)(c - '0');
                if (++digits > 7) return 0;
                started = true;
            } else if (started && (c == ' ' || c == '.' || c == ',' || c == '\'')) {
                continue;  // thousands separator
            } else if (started && c == 0xC2 && i + 1 < s.size() && (unsigned char)s[i + 1] == 0xA0) {
                i++;  // no-break space
            } else if (started && c == 0xE2 && i + 2 < s.size() && (unsigned char)s[i + 1] == 0x80 && (unsigned char)s[i + 2] == 0xAF) {
                i += 2;  // narrow no-break space
            } else if (started) {
                break;
            }
        }
        return digits >= 4 && v >= 4000 && v <= 1536000 ? v : 0;
    }

    // Recognizes AIMP 6.00 RC 2+ "Auto *" (and localized variants without a Hz number)
    static bool IsAutoEntry(const std::string& s) {
        std::string low = Lower(Trim(s));
        if (low.empty() || ParseRate(low) != 0) return false;
        if (low.find("auto") != std::string::npos) return true;
        if (low.find("\xD0\xB0\xD0\xB2\xD1\x82\xD0\xBE") != std::string::npos ||
            low.find("\xD0\x90\xD0\xB2\xD1\x82\xD0\xBE") != std::string::npos) return true;  // "авто" / "Авто"
        return low.find('*') != std::string::npos && low.size() <= 24;
    }

    // Parses a dropdown item: >= 4000 = Hz rate, kAutoRate (1) = "Auto *", 0 = unrecognized
    static uint32_t ParseEntry(const std::string& s) {
        if (uint32_t v = ParseRate(s)) return v;
        return IsAutoEntry(s) ? kAutoRate : 0;
    }

    static std::string Label(uint32_t v) {
        if (v == kAutoRate) return "Auto";
        return v ? Khz(v) : std::string("?");
    }

private:
    enum State { kIdle, kOpen, kFind, kApplied, kClosing };
    State state_ = kIdle;
    unsigned timer_ = 0;
    void* dlg_ = nullptr;
    bool catching_ = false;  // AIMP_MSG_CMD_OPTIONS runs: windows realized now are the plugin's
    std::vector<void*> caught_;
    bool hookSet_ = false;
    unsigned long hookId_ = 0;
    unsigned hookSignal_ = 0;
    gtk::GotPatch active_;
    bool closeSent_ = false;
    int64_t t0_ = 0, phaseAt_ = 0, appliedAt_ = 0, pressedAt_ = 0;
    int presses_ = 0, targetIdx_ = 0;
    void* list_ = nullptr;
    uint32_t target_ = 0;
    bool pageSet_ = false, pageHad_ = false;
    INT32 userPage_ = 0;
    std::vector<uint32_t> wanted_;
    std::function<uint32_t()> readRate_;
    Done done_;
    Result res_;

    // A window of the preferences: away from the window manager (override-redirect) and without shape - it is
    // never shown, has no taskbar entry and never takes the focus
    static void Hide(void* w) {
        gtk::Api& g = gtk::Api::Get();
        void* gw = g.widget_get_window(w);
        if (!gw) return;
        g.window_set_override_redirect(gw, 1);
        if (void* r = g.region_create()) {
            g.window_shape_combine_region(gw, r, 0, 0);
            g.window_input_shape_combine_region(gw, r, 0, 0);
            g.region_destroy(r);
        }
        g.window_set_skip_taskbar_hint(w, 1);
        g.window_set_skip_pager_hint(w, 1);
    }
    // Never leave a hidden window behind that AIMP might show to the user later: visible and normal again
    static void Reveal(void* w) {
        gtk::Api& g = gtk::Api::Get();
        void* gw = g.widget_get_window(w);
        if (!gw) return;
        g.window_shape_combine_region(gw, nullptr, 0, 0);
        g.window_input_shape_combine_region(gw, nullptr, 0, 0);
        g.window_set_override_redirect(gw, 0);
        g.window_set_skip_taskbar_hint(w, 0);
        g.window_set_skip_pager_hint(w, 0);
    }

    // Every window AIMP realizes while the plugin opens its preferences (they are created during that call)
    static int RealizeHook(void*, unsigned, const void* params, void*) {
        LiveRate& s = Get();
        gtk::Api& g = gtk::Api::Get();
        void* w = s.catching_ ? g.value_get_object(params) : nullptr;  // param_values[0]: the widget
        if (!w || !g.type_check_instance_is_a(w, g.window_get_type())) return 1;
        Hide(w);
        s.caught_.push_back(w);
        return 1;  // keep the hook
    }

    // AIMP asks which window is active: the hidden one while the plugin works in it (see 3. above)
    static void* ActiveWindow(void* screen) {
        LiveRate& s = Get();
        gtk::Api& g = gtk::Api::Get();
        if (s.Busy() && s.dlg_)
            if (void* gw = g.widget_get_window(s.dlg_)) return g.object_ref(gw);
        return g.screen_get_active_window(screen);
    }

    static int TimerProc(void*) {
        LiveRate& s = Get();
        if (s.state_ != kIdle) s.Step();
        if (s.state_ != kIdle) return 1;
        s.timer_ = 0;
        return 0;  // removes the timer
    }

    void OpenOnSoundOutput() {
        pageSet_ = pageHad_ = false;
        auto cfg = Service<IAIMPServiceConfig>(IID_IAIMPServiceConfig);
        auto key = MakeString(AR_T("Options\\ActivePage"));
        if (!cfg || !key) return;
        INT32 v = 0;
        pageHad_ = Succeeded(cfg->GetValueAsInt32(key.Get(), &v));
        userPage_ = v;
        if (pageHad_ && v == 0) return;
        pageSet_ = Succeeded(cfg->SetValueAsInt32(key.Get(), 0));
    }
    void RestorePage() {
        if (!pageSet_) return;
        pageSet_ = false;
        if (!pageHad_) return;
        auto cfg = Service<IAIMPServiceConfig>(IID_IAIMPServiceConfig);
        auto key = MakeString(AR_T("Options\\ActivePage"));
        if (cfg && key) cfg->SetValueAsInt32(key.Get(), userPage_);
    }

    bool Alive() const {
        if (!dlg_) return false;
        for (void* t : gtk::Toplevels())
            if (t == dlg_) return true;
        return false;
    }

    // The text the rate list shows: an AnsiString in the list's edit part (TACLEditSubClass), else in the list.
    // Returns >= 4000 for a numeric rate, kAutoRate (1) for "Auto *", or 0 if unreadable.
    static uint32_t Shown(void* list) {
        void* c = gtk::Control(list);
        if (!c) return 0;
        uint32_t fallback = 0;
        bool editAuto = false, fallbackAuto = false;
        std::string s;
        for (size_t off = sizeof(void*); off < 4096; off += sizeof(void*)) {
            void* f = gtk::PtrAt(c, off);
            if (!f) continue;
            std::string cls = gtk::FpcClass(f);
            if (cls.find("EditSubClass") != std::string::npos) {
                for (size_t o2 = sizeof(void*); o2 < 2048; o2 += sizeof(void*))
                    if (gtk::AnsiAt(gtk::PtrAt(f, o2), s)) {
                        if (uint32_t v = ParseRate(s)) return v;
                        if (IsAutoEntry(s)) editAuto = true;
                    }
            } else if (!fallback && cls.empty() && gtk::AnsiAt(f, s)) {
                if (uint32_t v = ParseRate(s)) fallback = v;
                else if (IsAutoEntry(s)) fallbackAuto = true;
            }
        }
        if (editAuto) return kAutoRate;
        if (fallback) return fallback;
        return fallbackAuto ? kAutoRate : 0;
    }

    void Step() {
        if (NowMs() - t0_ > 8000 && state_ != kClosing) { Finish(false, "timeout"); return; }
        gtk::Api& g = gtk::Api::Get();
        switch (state_) {
            case kOpen: {
                state_ = kFind;
                auto disp = Service<IAIMPServiceMessageDispatcher>(IID_IAIMPServiceMessageDispatcher);
                if (!disp) { Finish(false, "no message service"); return; }
                if (!hookSet_) {
                    hookSignal_ = g.signal_lookup("realize", g.widget_get_type());
                    hookId_ = hookSignal_ ? g.signal_add_emission_hook(hookSignal_, 0, &LiveRate::RealizeHook, nullptr, nullptr) : 0;
                    hookSet_ = hookId_ != 0;
                    if (!hookSet_) { Finish(false, "GTK hook not possible"); return; }
                }
                if (!active_.Set("gdk_screen_get_active_window", (void*)&LiveRate::ActiveWindow)) {
                    Finish(false, "AIMP's active window cannot be set (gdk_screen_get_active_window not imported)");
                    return;
                }
                OpenOnSoundOutput();
                // a preferences window AIMP kept from earlier (hidden) is shown again by AIMP: hide it first
                for (void* t : gtk::Toplevels()) {
                    void* c = gtk::Control(t);
                    if (c && gtk::FpcClass(c) == "TAIMPOptionsForm" && !g.widget_get_visible(t)) {
                        Hide(t);
                        caught_.push_back(t);
                    }
                }
                catching_ = true;
                disp->Send(AIMP_MSG_CMD_OPTIONS, 0, nullptr);  // AIMP creates (and shows) the window during this call
                catching_ = false;
                phaseAt_ = NowMs();
                for (void* t : gtk::Toplevels()) {
                    void* c = gtk::Control(t);
                    if (c && gtk::FpcClass(c) == "TAIMPOptionsForm" &&
                        std::find(caught_.begin(), caught_.end(), t) != caught_.end()) dlg_ = t;
                }
                if (!dlg_) { Finish(false, caught_.empty() ? "AIMP's preferences did not open" : "AIMP's preferences window not found"); return; }
                return;
            }
            case kFind: {
                if (!Alive()) { Finish(false, "AIMP's preferences closed"); return; }
                void* frame = gtk::Find(dlg_, "TAIMPOptionsFrameSoundOut");
                void* list = frame ? gtk::Find(frame, "TACLComboBox", "cbFreq") : nullptr;
                if (!list || !g.widget_is_visible(frame)) {
                    if (list && NowMs() - phaseAt_ > 500) {
                        res_.why = "AIMP's preferences opened on another page";
                        Close();
                        return;
                    }
                    if (NowMs() - phaseAt_ > 3000) Finish(false, frame ? "rate list not found" : "Sound Output page not found");
                    return;
                }
                res_.msPage = NowMs() - t0_;
                gtk::Focus(dlg_, true);
                g.widget_grab_focus(list);
                uint32_t cur = Shown(list);
                if (!cur) { Finish(false, "the rate list cannot be read"); return; }
                // AIMP 6.00 RC 2+ puts "Auto *" at index 0 for ALSA direct (hw: / CARD=) outputs: keep each
                // entry's true dropdown index so selecting a fixed rate is not shifted by 1 and "Auto *" works too.
                for (int i = 0; i < 40; i++) gtk::Key(list, gtk::kKeyUp);
                struct Item { int idx; uint32_t val; };
                std::vector<Item> items;
                std::vector<uint32_t> rates;
                bool hasAuto = false;
                for (int i = 0; i < 40; i++) {
                    uint32_t v = Shown(list);
                    if (!v || (!items.empty() && v == items.back().val)) break;
                    items.push_back({i, v});
                    if (v == kAutoRate) hasAuto = true;
                    else rates.push_back(v);
                    gtk::Key(list, gtk::kKeyDown);
                }
                res_.list = rates;
                res_.hasAuto = hasAuto;
                target_ = 0;
                int idx = -1;
                for (uint32_t w : wanted_) {
                    for (auto& it : items)
                        if (it.val == w) { target_ = w; idx = it.idx; break; }
                    if (target_) break;
                }
                if (!target_ || target_ == cur) {
                    res_.got = cur;
                    res_.ok = target_ != 0;
                    if (!target_) res_.why = tstring("AIMP does not offer ") + Label(wanted_.empty() ? 0 : wanted_[0]) + " for this device";
                    Close();  // Cancel: the list's position does not matter
                    return;
                }
                for (int i = 0; i < 40; i++) gtk::Key(list, gtk::kKeyUp);
                for (int i = 0; i < idx; i++) gtk::Key(list, gtk::kKeyDown);
                if (Shown(list) != target_) { Finish(false, "could not select " + Label(target_)); return; }
                void* apply = gtk::Find(dlg_, "TACLButton", "btnApply");
                if (!apply) { Finish(false, "Apply button not found"); return; }
                list_ = list;
                targetIdx_ = idx;
                PressApply(apply);
                appliedAt_ = pressedAt_;
                state_ = kApplied;
                return;
            }
            case kApplied: {
                uint32_t now = readRate_ ? readRate_() : 0;
                // Under load AIMP can still be busy with the list change when Apply arrives and ignores it:
                // select the rate again if needed and press Apply once more (pressing it twice does no harm)
                if (now != target_ && presses_ < 5 && NowMs() - pressedAt_ > 400 && Alive()) {
                    void* apply = gtk::Find(dlg_, "TACLButton", "btnApply");
                    if (apply && list_) {
                        if (Shown(list_) != target_) {
                            g.widget_grab_focus(list_);
                            for (int i = 0; i < 40; i++) gtk::Key(list_, gtk::kKeyUp);
                            for (int i = 0; i < targetIdx_; i++) gtk::Key(list_, gtk::kKeyDown);
                        }
                        PressApply(apply);
                    }
                }
                if (now == target_ || NowMs() - appliedAt_ > 2500) {
                    res_.msConfirmed = NowMs() - t0_;
                    res_.got = now;
                    res_.ok = now == target_;
                    if (!res_.ok) res_.why = "AIMP still reports " + Label(now) + " after Apply" +
                                                (presses_ > 1 ? " (pressed " + std::to_string(presses_) + " times)" : std::string());
                    res_.ms = res_.msConfirmed;
                    Done d = std::move(done_);
                    done_ = nullptr;
                    Result r = res_;
                    Close();
                    if (d) d(r);
                }
                return;
            }
            case kClosing: {
                if (Alive() && NowMs() - phaseAt_ > 400 && !closeSent_) {  // Cancel did not close it
                    closeSent_ = true;
                    gtk::CloseWindow(dlg_);
                }
                if (!Alive() || NowMs() - phaseAt_ > 1500) {
                    FinishNow();
                }
                return;
            }
            default: return;
        }
    }

    void PressApply(void* apply) {
        gtk::Focus(dlg_, true);
        gtk::Api::Get().widget_grab_focus(apply);
        gtk::Key(apply, gtk::kKeySpace);
        pressedAt_ = NowMs();
        presses_++;
    }

    void Close() {
        state_ = kClosing;
        phaseAt_ = NowMs();
        closeSent_ = false;
        if (!Alive()) return;
        if (void* cancel = gtk::Find(dlg_, "TACLButton", "btnCancel")) {
            gtk::Api::Get().widget_grab_focus(cancel);
            gtk::Key(cancel, gtk::kKeySpace);
        } else {
            gtk::CloseWindow(dlg_);
        }
    }

    // Ends the switch; the window is closed first (Cancel), the result is handed over afterwards
    void Finish(bool ok, const tstring& why) {
        res_.ok = ok;
        if (!ok && res_.why.empty()) res_.why = why;
        if (ok) res_.why = why;
        if (Alive() && state_ != kClosing) {
            Close();
            return;  // kClosing comes back to FinishNow
        }
        FinishNow();
    }
    void FinishNow() {
        if (done_) res_.ms = NowMs() - t0_;
        if (Alive()) {
            gtk::Focus(dlg_, false);
            Reveal(dlg_);  // could not be closed: the user sees it and can close it
            Log(AR_T("AIMP's preferences window could not be closed - it is shown"));
        }
        for (void* t : gtk::Toplevels())  // other windows caught while opening (normally none)
            if (t != dlg_ && std::find(caught_.begin(), caught_.end(), t) != caught_.end()) Reveal(t);
        caught_.clear();
        catching_ = false;
        active_.Undo();
        RestorePage();
        dlg_ = nullptr;
        state_ = kIdle;
        Done d = std::move(done_);
        done_ = nullptr;
        Result r = res_;
        if (d) d(r);
    }
};

}  // namespace lnx
}  // namespace ar
