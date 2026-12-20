// Linux: access to AIMP's own GTK 3 windows from inside its process (2.9.0).
//
// AIMP for Linux is built with Lazarus (Free Pascal) on GTK 3. The plugin does not link against GTK: AIMP has
// loaded it already, so every function is looked up at run time (dlsym). Each GTK widget of AIMP carries a
// pointer to AIMP's own control object ("lclwidget"); the Free Pascal class name and the component name of
// that object (e.g. TACLComboBox "cbFreq") identify a control whatever AIMP's language is - like the window
// classes on Windows. Memory of AIMP's objects is only read after checking that it is readable.
#pragma once
#include <dlfcn.h>
#include <elf.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ar {
namespace lnx {
namespace gtk {

struct GList { void* data; GList* next; GList* prev; };
struct Alloc { int x, y, w, h; };

// GdkEventKey / GdkEventFocus / GdkEventAny of GTK 3 (public structures)
struct KeyEvent {
    int type; void* window; signed char send_event; unsigned time; unsigned state; unsigned keyval;
    int length; char* string; unsigned short hardware_keycode; unsigned char group; unsigned is_modifier : 1;
};
struct FocusEvent { int type; void* window; signed char send_event; short in; };
struct AnyEvent { int type; void* window; signed char send_event; };

enum : int { kDelete = 0, kKeyPress = 8, kKeyRelease = 9, kFocusChange = 12 };
enum : unsigned { kKeyUp = 0xff52, kKeyDown = 0xff54, kKeySpace = 0x20, kKeyEscape = 0xff1b };

// The functions the plugin needs; null if AIMP has not loaded GTK (then nothing here is used)
struct Api {
    GList* (*window_list_toplevels)();
    void (*list_free)(GList*);
    void (*container_forall)(void*, void (*)(void*, void*), void*);
    unsigned long (*container_get_type)();
    unsigned long (*window_get_type)();
    unsigned long (*widget_get_type)();
    int (*type_check_instance_is_a)(void*, unsigned long);
    void* (*object_get_data)(void*, const char*);
    void* (*object_ref)(void*);
    void (*object_unref)(void*);
    int (*widget_get_visible)(void*);
    int (*widget_is_visible)(void*);
    int (*widget_get_mapped)(void*);
    void* (*widget_get_window)(void*);
    void* (*widget_get_toplevel)(void*);
    void (*widget_grab_focus)(void*);
    int (*widget_translate_coordinates)(void*, void*, int, int, int*, int*);
    void (*widget_get_allocation)(void*, Alloc*);
    void* (*event_new)(int);
    void (*event_free)(void*);
    void (*event_set_device)(void*, void*);
    void (*main_do_event)(void*);
    void* (*display_get_default)();
    void* (*display_get_default_seat)(void*);
    void* (*seat_get_keyboard)(void*);
    void* (*keymap_get_for_display)(void*);
    int (*keymap_get_entries_for_keyval)(void*, unsigned, void**, int*);
    void (*g_free)(void*);
    void (*window_set_override_redirect)(void*, int);
    void (*window_shape_combine_region)(void*, void*, int, int);
    void (*window_input_shape_combine_region)(void*, void*, int, int);
    void* (*region_create)();
    void (*region_destroy)(void*);
    void (*window_move)(void*, int, int);
    void (*window_set_skip_taskbar_hint)(void*, int);
    void (*window_set_skip_pager_hint)(void*, int);
    unsigned (*signal_lookup)(const char*, unsigned long);
    unsigned long (*signal_add_emission_hook)(unsigned, unsigned, int (*)(void*, unsigned, const void*, void*), void*, void*);
    void (*signal_remove_emission_hook)(unsigned, unsigned long);
    void* (*value_get_object)(const void*);
    unsigned (*timeout_add)(unsigned, int (*)(void*), void*);
    int (*source_remove)(unsigned);
    void* (*screen_get_active_window)(void*);
    bool ok = false;

    static Api& Get() {
        static Api a = Load();
        return a;
    }

private:
    template <typename T>
    static bool Sym(T& f, const char* name) {
        f = (T)dlsym(RTLD_DEFAULT, name);
        return f != nullptr;
    }
    static Api Load() {
        Api a;
        bool ok = true;
        ok &= Sym(a.window_list_toplevels, "gtk_window_list_toplevels");
        ok &= Sym(a.list_free, "g_list_free");
        ok &= Sym(a.container_forall, "gtk_container_forall");
        ok &= Sym(a.container_get_type, "gtk_container_get_type");
        ok &= Sym(a.window_get_type, "gtk_window_get_type");
        ok &= Sym(a.widget_get_type, "gtk_widget_get_type");
        ok &= Sym(a.type_check_instance_is_a, "g_type_check_instance_is_a");
        ok &= Sym(a.object_get_data, "g_object_get_data");
        ok &= Sym(a.object_ref, "g_object_ref");
        ok &= Sym(a.object_unref, "g_object_unref");
        ok &= Sym(a.widget_get_visible, "gtk_widget_get_visible");
        ok &= Sym(a.widget_is_visible, "gtk_widget_is_visible");
        ok &= Sym(a.widget_get_mapped, "gtk_widget_get_mapped");
        ok &= Sym(a.widget_get_window, "gtk_widget_get_window");
        ok &= Sym(a.widget_get_toplevel, "gtk_widget_get_toplevel");
        ok &= Sym(a.widget_grab_focus, "gtk_widget_grab_focus");
        ok &= Sym(a.widget_translate_coordinates, "gtk_widget_translate_coordinates");
        ok &= Sym(a.widget_get_allocation, "gtk_widget_get_allocation");
        ok &= Sym(a.event_new, "gdk_event_new");
        ok &= Sym(a.event_free, "gdk_event_free");
        ok &= Sym(a.event_set_device, "gdk_event_set_device");
        ok &= Sym(a.main_do_event, "gtk_main_do_event");
        ok &= Sym(a.display_get_default, "gdk_display_get_default");
        ok &= Sym(a.display_get_default_seat, "gdk_display_get_default_seat");
        ok &= Sym(a.seat_get_keyboard, "gdk_seat_get_keyboard");
        ok &= Sym(a.keymap_get_for_display, "gdk_keymap_get_for_display");
        ok &= Sym(a.keymap_get_entries_for_keyval, "gdk_keymap_get_entries_for_keyval");
        ok &= Sym(a.g_free, "g_free");
        ok &= Sym(a.window_set_override_redirect, "gdk_window_set_override_redirect");
        ok &= Sym(a.window_shape_combine_region, "gdk_window_shape_combine_region");
        ok &= Sym(a.window_input_shape_combine_region, "gdk_window_input_shape_combine_region");
        ok &= Sym(a.region_create, "cairo_region_create");
        ok &= Sym(a.region_destroy, "cairo_region_destroy");
        ok &= Sym(a.window_move, "gtk_window_move");
        ok &= Sym(a.window_set_skip_taskbar_hint, "gtk_window_set_skip_taskbar_hint");
        ok &= Sym(a.window_set_skip_pager_hint, "gtk_window_set_skip_pager_hint");
        ok &= Sym(a.signal_lookup, "g_signal_lookup");
        ok &= Sym(a.signal_add_emission_hook, "g_signal_add_emission_hook");
        ok &= Sym(a.signal_remove_emission_hook, "g_signal_remove_emission_hook");
        ok &= Sym(a.value_get_object, "g_value_get_object");
        ok &= Sym(a.timeout_add, "g_timeout_add");
        ok &= Sym(a.source_remove, "g_source_remove");
        ok &= Sym(a.screen_get_active_window, "gdk_screen_get_active_window");
        a.ok = ok;
        return a;
    }
};

// ---- reading AIMP's (Free Pascal) objects safely: write() into a pipe fails with EFAULT for unreadable memory
inline bool Readable(const void* p, size_t n) {
    static int fd[2] = {-1, -1};
    if (fd[0] < 0 && pipe(fd) != 0) return false;
    if ((uintptr_t)p < 4096 || n > 4096) return false;
    char buf[4096];
    if (write(fd[1], p, n) != (ssize_t)n) return false;
    return read(fd[0], buf, n) == (ssize_t)n;
}

inline void* PtrAt(const void* base, size_t off) {
    const char* a = (const char*)base + off;
    return Readable(a, sizeof(void*)) ? *(void* const*)a : nullptr;
}

// Free Pascal class name: VMT pointer at offset 0, the class name (ShortString) at VMT + 3 pointers
inline std::string FpcClass(const void* obj) {
    void* vmt = PtrAt(obj, 0);
    if (!vmt) return std::string();
    const unsigned char* s = (const unsigned char*)PtrAt(vmt, 3 * sizeof(void*));
    if (!s || !Readable(s, 1) || !s[0] || !Readable(s, (size_t)s[0] + 1)) return std::string();
    std::string r((const char*)s + 1, s[0]);
    for (char c : r)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return std::string();
    return r;
}

// Free Pascal AnsiString: pointer to the text, length in the word before it
inline bool AnsiAt(const void* p, std::string& out) {
    if (!p || !Readable((const char*)p - sizeof(intptr_t), sizeof(intptr_t))) return false;
    intptr_t len = *(const intptr_t*)((const char*)p - sizeof(intptr_t));
    if (len <= 0 || len > 512 || !Readable(p, (size_t)len + 1) || ((const char*)p)[len] != 0) return false;
    out.assign((const char*)p, (size_t)len);
    for (unsigned char c : out)
        if (c < 32) return false;
    return true;
}

// AIMP's control behind a GTK widget (the first field of the widget's wrapper that is not a GTK wrapper)
inline void* Control(void* widget) {
    Api& g = Api::Get();
    void* w = g.object_get_data(widget, "lclwidget");
    if (!w) return nullptr;
    for (size_t off = sizeof(void*); off < 2048; off += sizeof(void*)) {
        void* f = PtrAt(w, off);
        if (!f) continue;
        std::string c = FpcClass(f);
        if (c.size() > 1 && c[0] == 'T' && c.compare(0, 8, "TACLGtk3") != 0 && c.compare(0, 7, "TThread") != 0) return f;
    }
    return nullptr;
}

// Component name (TComponent.Name, e.g. "btnApply"); empty if it cannot be read
inline std::string Name(void* control) {
    std::string n;
    if (!control || !AnsiAt(PtrAt(control, 5 * sizeof(void*)), n)) return std::string();
    for (char c : n)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return std::string();
    return n;
}

inline void Collect(void* w, void* v) {
    Api& g = Api::Get();
    ((std::vector<void*>*)v)->push_back(w);
    if (g.type_check_instance_is_a(w, g.container_get_type())) g.container_forall(w, &Collect, v);
}
inline std::vector<void*> Widgets(void* top) {
    std::vector<void*> r;
    if (top) Collect(top, &r);
    return r;
}

inline std::vector<void*> Toplevels() {
    Api& g = Api::Get();
    std::vector<void*> r;
    GList* l = g.window_list_toplevels();
    for (GList* i = l; i; i = i->next) r.push_back(i->data);
    if (l) g.list_free(l);
    return r;
}

// First widget below 'top' whose control has this class (and name, if given)
inline void* Find(void* top, const char* cls, const char* name = nullptr) {
    for (void* w : Widgets(top)) {
        void* c = Control(w);
        if (c && FpcClass(c) == cls && (!name || Name(c) == name)) return w;
    }
    return nullptr;
}

inline void* KeyboardDevice() {
    Api& g = Api::Get();
    void* d = g.display_get_default();
    void* seat = d ? g.display_get_default_seat(d) : nullptr;
    return seat ? g.seat_get_keyboard(seat) : nullptr;
}

// A key press and release as if typed while the window of 'w' has the keyboard focus
inline void Key(void* w, unsigned keyval) {
    Api& g = Api::Get();
    void* top = g.widget_get_toplevel(w);
    void* win = top ? g.widget_get_window(top) : nullptr;
    if (!win) return;
    unsigned short code = 0;
    struct KeymapKey { unsigned keycode; int group; int level; };
    KeymapKey* keys = nullptr;
    int n = 0;
    void* km = g.keymap_get_for_display(g.display_get_default());
    if (km && g.keymap_get_entries_for_keyval(km, keyval, (void**)&keys, &n) && n > 0) code = (unsigned short)keys[0].keycode;
    if (keys) g.g_free(keys);
    for (int type : {kKeyPress, kKeyRelease}) {
        KeyEvent* e = (KeyEvent*)g.event_new(type);
        if (!e) return;
        e->window = g.object_ref(win);
        e->send_event = 1;
        e->keyval = keyval;
        e->hardware_keycode = code;
        if (void* dev = KeyboardDevice()) g.event_set_device(e, dev);
        g.main_do_event(e);
        g.event_free(e);  // also releases the window reference
    }
}

// GTK's idea of "this window has the keyboard focus" - only inside AIMP, the real focus stays where it is
inline void Focus(void* top, bool in) {
    Api& g = Api::Get();
    void* win = top ? g.widget_get_window(top) : nullptr;
    if (!win) return;
    FocusEvent* e = (FocusEvent*)g.event_new(kFocusChange);
    if (!e) return;
    e->window = g.object_ref(win);
    e->send_event = 1;
    e->in = in ? 1 : 0;
    if (void* dev = KeyboardDevice()) g.event_set_device(e, dev);
    g.main_do_event(e);
    g.event_free(e);
}

// The window's close button (like WM_CLOSE)
inline void CloseWindow(void* top) {
    Api& g = Api::Get();
    void* win = top ? g.widget_get_window(top) : nullptr;
    if (!win) return;
    AnyEvent* e = (AnyEvent*)g.event_new(kDelete);
    if (!e) return;
    e->window = g.object_ref(win);
    e->send_event = 1;
    g.main_do_event(e);
    g.event_free(e);
}

// ---- replacing one of AIMP's imported functions for a moment (its entry in AIMP's import table, the GOT)
class GotPatch {
    void** slot_ = nullptr;
    void* old_ = nullptr;
    bool relro_ = false;

    struct Q { const char* name; void** slot; bool relro; };
    static int Cb(dl_phdr_info* info, size_t, void* data) {
        Q* q = (Q*)data;
        if (info->dlpi_name && info->dlpi_name[0]) return 0;  // the program itself comes first, without a name
        const ElfW(Dyn)* dyn = nullptr;
        uintptr_t relroFrom = 0, relroTo = 0;
        for (int i = 0; i < info->dlpi_phnum; i++) {
            const ElfW(Phdr)& p = info->dlpi_phdr[i];
            if (p.p_type == PT_DYNAMIC) dyn = (const ElfW(Dyn)*)(info->dlpi_addr + p.p_vaddr);
            if (p.p_type == PT_GNU_RELRO) { relroFrom = info->dlpi_addr + p.p_vaddr; relroTo = relroFrom + p.p_memsz; }
        }
        if (!dyn) return 1;
        const ElfW(Sym)* sym = nullptr;
        const char* str = nullptr;
        const ElfW(Rela)* jmp = nullptr;
        const ElfW(Rela)* rela = nullptr;
        size_t jmpSize = 0, relaSize = 0;
        for (const ElfW(Dyn)* d = dyn; d->d_tag != DT_NULL; d++) {
            switch (d->d_tag) {
                case DT_SYMTAB: sym = (const ElfW(Sym)*)d->d_un.d_ptr; break;
                case DT_STRTAB: str = (const char*)d->d_un.d_ptr; break;
                case DT_JMPREL: jmp = (const ElfW(Rela)*)d->d_un.d_ptr; break;
                case DT_PLTRELSZ: jmpSize = d->d_un.d_val; break;
                case DT_RELA: rela = (const ElfW(Rela)*)d->d_un.d_ptr; break;
                case DT_RELASZ: relaSize = d->d_un.d_val; break;
            }
        }
        if (!sym || !str) return 1;
        auto scan = [&](const ElfW(Rela)* r, size_t size) {
            for (size_t i = 0; r && i < size / sizeof(ElfW(Rela)); i++) {
                unsigned t = (unsigned)ELF64_R_TYPE(r[i].r_info);
                if (t != R_X86_64_JUMP_SLOT && t != R_X86_64_GLOB_DAT) continue;
                if (strcmp(str + sym[ELF64_R_SYM(r[i].r_info)].st_name, q->name) != 0) continue;
                q->slot = (void**)(info->dlpi_addr + r[i].r_offset);
                q->relro = (uintptr_t)q->slot >= relroFrom && (uintptr_t)q->slot < relroTo;
            }
        };
        scan(jmp, jmpSize);
        scan(rela, relaSize);
        return 1;
    }
    static bool Write(void** slot, void* value, bool relro) {
        long pg = sysconf(_SC_PAGESIZE);
        void* page = (void*)((uintptr_t)slot & ~(uintptr_t)(pg - 1));
        if (mprotect(page, (size_t)pg, PROT_READ | PROT_WRITE) != 0) return false;
        __atomic_store_n(slot, value, __ATOMIC_SEQ_CST);
        if (relro) mprotect(page, (size_t)pg, PROT_READ);
        return true;
    }

public:
    // true if AIMP imports the function and its entry now points to 'fn'
    bool Set(const char* name, void* fn) {
        if (slot_) return true;
        Q q{name, nullptr, false};
        dl_iterate_phdr(&GotPatch::Cb, &q);
        if (!q.slot) return false;
        old_ = *q.slot;
        relro_ = q.relro;
        if (!Write(q.slot, fn, relro_)) return false;
        slot_ = q.slot;
        return true;
    }
    void Undo() {
        if (!slot_) return;
        Write(slot_, old_, relro_);
        slot_ = nullptr;
    }
    ~GotPatch() { Undo(); }
};

}  // namespace gtk
}  // namespace lnx
}  // namespace ar
