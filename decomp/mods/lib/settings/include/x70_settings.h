/* Shared strict-JSON settings. Mods own typed codecs and task-safe publication.
 * All normal sections live in FUJIMOD\SETTINGS.JSN; AF owns FUJIMOD\AF.JSN.
 * Saves update the owners that requested a write and preserve other members. */
#ifndef X70_SETTINGS_H
#define X70_SETTINGS_H
/* A part of this library declares no section, and does not have the body's header in its path. */
#ifndef FM_SETTINGS_PART
#include <target/fm_settings_storage.h>
#endif
#include "fm_event.h"
#include "fm_settings_changed.h"
#include "fm_settings.h"
#include "../../../include/fm_mod_declarations.h"

/* Section descriptors and live values are shared between the processor cores,
 * so they link into the image's shared storage. */
#if defined(__APPLE__)
#define FM_NATIVE_SETTINGS_SHARED __attribute__((section("__DATA,__x70_shared")))
#else
#define FM_NATIVE_SETTINGS_SHARED __attribute__((section(".x70mod.shared.settings")))
#endif
struct x70_json_writer;
struct FM_NativeSettingsTicket;
/* Caller reserves both buffers. Capture copies committed state without
 * blocking. The worker encodes its own frozen copy after the write gate. */
struct FM_NativeSettingsCapture {
    void *queued,*writing;
    size_t size;
    void (*capture)(void *);
    int (*encode)(const void *,struct x70_json_writer *);
};
/* A menu choice. Focalized UI shows `description`, when given, below the
 * choices while this one is focused. */
struct x70_setting_choice { const char *name; int value; const char *description; };
struct x70_settings_io {
    int state,status,handle,bytes,save_request,loads,saves,errors,last_error,found,applied,length,captured_generation,ticks,busy_ticks;
};
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
/* An independent whole document enrolled at boot. The codec receives the
 * root, or "{}" on an absent file, and the requested aligned scratch from
 * the service's idle output arena. Neither pointer escapes the callback. */
struct FM_NativeSettingsDocument {
    int capacity;
    unsigned int decode_workspace;
    int (*decode)(const char *, int, void *);
};
#endif
/* A built-in document's text: the longest file plus its terminator. */
#define X70_SETTINGS_DOCUMENT_BYTES 8192
struct x70_settings_file {
    const char *section; /* unique property path (e.g. controls.dial), or "experimental" for AF */
    const char *filename;
    int (*decode)(const char *,int); /* validate, then publish; -16 retries without completing the load */
    int (*encode)(struct x70_json_writer *);      /* negative on invalid state or capacity */
    char *buffer; int buffer_size;
    void (*applied)(int);
    int (*ready)(void);
    struct x70_settings_io io;
    unsigned int revision,requested,completed,failed;
    int registered;
    unsigned int document_index; /* library-owned, fixed at registration */
    /* Optional owner policy for reading a section with an unsaved edit. */
    int (*merge_pending)(const char *,int);
    /* XPP: the section's values concern playback only and may be applied in PLAY. */
    int play;
    FM_SettingsMedium requested_medium;
    enum FM_SettingsFailure save_failure;
    struct FM_NativeSettingsTicket *tickets;
    const struct FM_NativeSettingsCapture *capture;
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    const struct FM_NativeSettingsDocument *named_document;
#endif
    /* AF.JSN only: the owner's X70_SETTINGS_DOCUMENT_BYTES, 64-byte aligned buffer for that
     * document's text, so a build without an AF owner carries none. */
    char *document_text;
};
/* Caller-owned receipt for a native codec. Keep this zero-initialized and
 * live until release. Querying it does not sample the SD card or start I/O. */
struct FM_NativeSettingsTicket {
    struct FM_SettingsTicketResult result;
    struct FM_NativeSettingsTicket *next;
    struct x70_settings_file *owner;
};
/* Pass a ticket only when the caller needs to observe the outcome. */
void FM_NativeSettingsRequestSave(struct x70_settings_file *, struct FM_NativeSettingsTicket *);
struct FM_SettingsTicketResult FM_NativeSettingsAskTicket(const struct FM_NativeSettingsTicket *);
void FM_NativeSettingsReleaseTicket(struct FM_NativeSettingsTicket *);
bool FM_NativeSettingsSavePending(void);
struct FM_NativeSettingsStamp {
    FM_SettingsMedium medium;
    FM_SettingsRevision revision;
};
bool FM_NativeSettingsReadStamp(const struct x70_settings_file *, struct FM_NativeSettingsStamp *);
bool FM_NativeSettingsCheckStamp(const struct x70_settings_file *, struct FM_NativeSettingsStamp);
bool FM_NativeSettingsSaveOn(struct x70_settings_file *, FM_SettingsMedium);
bool FM_NativeSettingsRequestSaveOn(struct x70_settings_file *, FM_SettingsMedium, struct FM_NativeSettingsTicket *);
/* How the current SD card's first load ended for this owner: what it found,
 * whether the values came from the SD card, and whether a failed read will be
 * tried again. Waiting until that load has reached the owner. */
struct FM_SettingsLoadStatus FM_NativeSettingsLoadStatus(const struct x70_settings_file *);
#ifdef XPP_SETTINGS_BUNDLE_HEAP
/* The ui task's queue (0 when it took the callback), which the recipes
 * bundle's owner names before it starts: the bundle's buffers are blocks of
 * stock's heap, taken and given back on that task. */
extern int (*FM_settingsBundlePost)(void (*callback)(void));
#endif
/* Snapshot of the native counters serialized in the bug report. */
struct FM_NativeSettingsDiagnostic {
    const char *document,*path;
    FM_SettingsRevision revision,requested,completed,failed;
    int status,error;
    struct FM_SettingsLoadStatus load;
};
void FM_NativeSettingsVisit(void (*visit)(void *,const struct FM_NativeSettingsDiagnostic *),void *);
/* Once per boot, after FM_BootBackground: every document's first read has
 * finished (or failed) and every owner registered so far was applied, so
 * what stock draws from the owners' values is what the SD card saved. */
FM_NOTICE_EVENT(FM_SettingsRead, FM_EVENT_TASK, "settings work", 0, 0);
/* A retained save ticket changed from pending or was covered by a retry. */
struct FM_SettingsSaved { const struct x70_settings_file *file; };
FM_EVENT(FM_SettingsSaved, FM_EVENT_TASK, "settings work and save contexts", 0, 0);
#define X70_SETTINGS_SECTION(path,read,write,bytes,capacity,notify,...) \
    {.section=(path),.filename="SETTINGS.JSN",.decode=(read),.encode=(write), \
     .buffer=(bytes),.buffer_size=(capacity),.applied=(notify), __VA_ARGS__}
/* Registered owners across the settings documents. The X70 release preset
 * exceeds 48 owners. Keep one slot for each bit of the existing owner mask. */
#define X70_SETTINGS_MAX_FILES 64
/* Components of a section path (controls.dial is two). A save writes one
 * nesting level per component on the stock timer task's stack. */
#define X70_SETTINGS_SECTION_DEPTH 3
struct x70_settings_runtime {
    struct x70_settings_file *files[X70_SETTINGS_MAX_FILES];
    int count; unsigned int handle; int period_ms,running,last_status,ticks;
    /* salvaged: damaged documents loaded in part (lib/settings DESIGN.md).
     * full: 1 once a save had to leave a section out (no room): the UI
     * shows SETTINGS FULL and sets 2; never cleared until power-off. */
    int salvaged; volatile int full;
    /* booted: FM_BootBackground has run (settings_boot.c). */
    int booted;
    /* What SETTINGS NOT SAVED still has to report, a bit per document for each
     * of: its last save failed on the SD card (cleared by its own next good
     * save); its damaged file lost sections when read (kept until shown). The
     * UI passes the bits it showed to FM_SettingsNotSavedShown. */
    volatile int not_saved;
};
extern struct x70_settings_runtime x70_settings_runtime;
static inline void FM_SettingsNotSavedShown(int shown)
{ (void)__sync_fetch_and_and(&x70_settings_runtime.not_saved,~shown); }
/* Owners call this after publishing a change that does not request a save. */
void FM_NativeSettingsPublish(struct x70_settings_file *);
/* Register an owner at boot. The owner keeps its defaults until its first
 * settings read. */
/* XPP: nonzero while a mod lets saves (and loads) run outside REC or with a menu open, for a
 * moment the camera is about to stop (QUICK START's POWER OFF decision) or may be switched off on a screen of stock's
 * (START after SET-UP RESET). Set it briefly, and only while it is 0: whoever set it clears it. */
extern volatile int x70_settings_power_window;
/* XPP targets with XPP_UI_MODE_PLAY: nonzero while a page open in PLAY has an unsaved change and needs
 * the card for nothing else, or whose settings are not loaded yet. Saves then run in PLAY, and so does the
 * first read, which applies only sections with .play there. The page clears it on closing. A page that
 * lies over a stock menu and drives it (the RAW editor over RAW CONVERSION) sets PLAY_OVER_MENU while
 * that menu does nothing: menu_open then does not hold the save back. */
extern volatile int x70_settings_play_window;
int x70_settings_start(struct x70_settings_file *,int);
int x70_settings_register(struct x70_settings_file *,int);
/* 1 until a document's first read is done and its sections have their values. */
int x70_settings_booting(void);
/* settings_boot.c, at FM_BootBackground: start the timer for the owners
 * registered during boot. */
void x70_settings_boot_done(void);
/* settings/exr2, at FM_BootScreenOn: the same, where stock can schedule by then. */
void x70_settings_screen_on(void);
/* 1 when this owner's section has been decoded from the current card's
 * document (a missing file decodes as defaults); 0 before that, after a
 * failed read or a malformed document, and after card removal until the
 * next card's document is decoded. */
int x70_settings_loaded(const struct x70_settings_file *);
/* Outcome of the current card's load for this owner: 0 pending, 1 decoded,
 * negative when the document could not be read or parsed (a failed read is
 * reread in the background and may still become 1) or when
 * x70_settings_start refused the owner. */
int x70_settings_load_status(const struct x70_settings_file *);
/* Schedule a reread for the given owners of one document. Retry -16 while
 * the document is busy. Query completion on any of the requested owners
 * before issuing another refresh on that document. */
int FM_SettingsRequestRefresh(struct x70_settings_file *const owners[],unsigned int count);
int FM_SettingsRefreshStatus(const struct x70_settings_file *);
void x70_settings_tick(struct x70_settings_file *);
int x70_settings_parse(struct x70_settings_file *,int);
int x70_settings_format(struct x70_settings_file *);
/* XPP_SETTINGS_BUNDLE (x100f-212): a whole-document owner's text as last read or written, or 0. */
const char *x70_settings_text(const struct x70_settings_file *,int *);
/* A7 settings providers enumerate declarations when the SD card is ready. */
#if defined(__APPLE__)
#define XPP_SETTINGS_SECTION_(name) "__DATA,__xpp_files"
#else
#define XPP_SETTINGS_SECTION_(name) ".xpp.settings_files." #name
#endif
#define XPP_SETTINGS_FILE(file)                                                  \
    static struct x70_settings_file *const xpp_settings_entry_##file             \
        __attribute__((used, section(XPP_SETTINGS_SECTION_(file)))) = &(file)

/* Declare the section and its startup together. EARLY_SAFE owners can
 * register before scheduling is available. WHEN_READY owners start when
 * the provider can schedule reads. Preserve the EXR II registration order
 * and identify each generated subscriber by the section it owns. */
#define FM_NATIVE_SETTINGS_SECTION(file, phase, path, ...)                  \
    FM_NATIVE_SETTINGS_SHARED struct x70_settings_file file =              \
        X70_SETTINGS_SECTION(path, __VA_ARGS__);                          \
    FM_NATIVE_SETTINGS_##phase(file, path)
#if defined(A7_CARD_TARGET)
#define FM_NATIVE_SETTINGS_EARLY_SAFE(file, path) XPP_SETTINGS_FILE(file)
#define FM_NATIVE_SETTINGS_WHEN_READY(file, path) XPP_SETTINGS_FILE(file)
#elif defined(FM_SETTINGS_ARE_STORED) && !FM_SETTINGS_ARE_STORED
/* Nothing is read or saved here, so a section has nothing to start. */
#define FM_NATIVE_SETTINGS_EARLY_SAFE(file, path) _Static_assert(sizeof(file) && sizeof(path), "A settings section")
#define FM_NATIVE_SETTINGS_WHEN_READY(file, path) FM_NATIVE_SETTINGS_EARLY_SAFE(file, path)
#else
#define FM_NATIVE_SETTINGS_EARLY_SAFE(file, path)                                   \
    static void file##_register(void) { (void)x70_settings_register(&(file), 300); } \
    FM_ON_NAMED(FM_BootSettings, file##_register, path)
#define FM_NATIVE_SETTINGS_WHEN_READY(file, path)                                   \
    static void file##_start(void) { (void)x70_settings_start(&(file), 300); }       \
    FM_ON_NAMED(FM_BootScreenOn, file##_start, path)
#endif

#endif
