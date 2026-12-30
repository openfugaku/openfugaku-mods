/* Shared SETTINGS.JSN sections and independent settings documents.
 * Card service callbacks belong to cardio; all decoding and publication happen
 * on the settings run, never on the storage task. What touches the camera is
 * behind settings_platform.h (lib/settings/camera). */
#include <string.h>
#include <limits.h>
#include "x70_settings.h"
#include "target/fm_settings_platform.h"
#include "target/fm_settings_schedule.h"
#include "target/fm_settings_state.h"
#include "settings_ticket.h"
#include "x70_json.h"
/* Every save writes the whole file in place: cardio's write_at (an append-mode open, a seek to 0, the
 * write and the close), never a temporary file and never a delete. The file is plain JSON: the
 * document, then newlines up to the file's previous size (DESIGN.md, Saves). */
#include "settings_log.h"
#define CAPACITY FM_SETTINGS_DOCUMENT_BYTES
/* Longest document written: a read that fills CAPACITY-1 is oversized. */
#define LIMIT (CAPACITY-2)
/* Room kept for the closing braces while sections are added. */
#define RESERVE 64
/* Rereads after a failed document read on one card: 2+4+8+16 ticks, about
 * 9 s at the 300 ms period. Owners see the failure at once, as before, so
 * they never wait on the retries; a successful reread applies the sections.
 * A missing file, an oversized or malformed document is final. */
#define READ_RETRIES 4
#define READ(v) (*(volatile __typeof__(v) *)&(v))
enum {UNLOADED,READING,READY,WRITING};
#define documents FM_settingsDocuments
/* Card I/O is serialized, but a completed callback may precede its timer
 * drain. Retain ownership until that document has copied the finished bytes. */
#ifdef SETTINGS_BORROWED_MEMORY
/* From the heap while a save is pending (save_memory). */
static void *document_output_block;
static char *document_output;       /* on a 64-byte line in the block: cardio's rule for a write source */
#else
#define document_output FM_settingsOutput
#endif
#if defined(FM_SETTINGS_NAMED_DOCUMENTS) || defined(SETTINGS_BORROWED_MEMORY)
static char *aligned_buffer(void *block)
{
    return (char *)(((uintptr_t)block + 63u) & ~(uintptr_t)63u);
}
#endif
#define INDEX(doc) ((unsigned int)((doc)-documents))
#define JOB(doc) FM_SettingsCard_job(INDEX(doc))
#ifdef XPP_SETTINGS_BUNDLE
#define WHOLE(doc) ((doc)->is_whole)
#define BUILTIN_TEXT(doc) ((doc)->is_whole?(doc)->whole:(doc)->text)
#define BUILTIN_CAP(doc) ((doc)->is_whole?BUNDLE_CAPACITY:CAPACITY)
#define BUILTIN_OUTPUT(doc) ((doc)->is_whole?bundle_output:document_output)
#define BUILTIN_OUTPUT_SIZE(doc) ((doc)->is_whole?(int)BUNDLE_OUTPUT:CAPACITY)
#else
#define BUILTIN_TEXT(doc) ((doc)->text)
#define BUILTIN_CAP(doc) CAPACITY
#define BUILTIN_OUTPUT(doc) document_output
#define BUILTIN_OUTPUT_SIZE(doc) CAPACITY
#endif
static const char *const document_names[3]={"SETTINGS.JSN","AF.JSN","RECIPES.JSN"};
static struct document *output_owner;
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
static const struct FM_NativeSettingsDocument *named_document;
static void *named_text_block, *output_block;
static char *extended_output;
#define NAMED(doc) ((doc) == &documents[BUILTIN_DOCUMENTS])
static const char *named_name;
#define NAME(doc) (NAMED(doc) ? named_name : document_names[(doc)-documents])
#define CAP(doc) (NAMED(doc) ? named_document->capacity : BUILTIN_CAP(doc))
#define OUTPUT_SIZE(doc) (NAMED(doc) ? CAP(doc) : BUILTIN_OUTPUT_SIZE(doc))
#define OUTPUT(doc) (NAMED(doc) && extended_output ? extended_output : BUILTIN_OUTPUT(doc))

static bool named_text_ready(struct document *doc)
{
    if (doc->text) return true;
    named_text_block = FM_SettingsPlatform_allocate(CAP(doc) + 63u);
    if (!named_text_block) return false;
    doc->text = aligned_buffer(named_text_block);
    return true;
}

/* Most documents keep using the existing output buffer. A larger operation
 * leases a growable output block until cardio and the timer have both drained.
 * Typed decode scratch uses allocated storage even if it is small. */
static bool output_ready(unsigned int size, bool typed)
{
#ifndef SETTINGS_BORROWED_MEMORY
    if (!typed && size <= sizeof document_output) return true;
#endif
    output_block = FM_SettingsPlatform_allocate(size + 63u);
    if (!output_block) return false;
    extended_output = aligned_buffer(output_block);
    return true;
}

#else
#define NAMED(doc) ((void)(doc), 0)
#define NAME(doc) (document_names[(doc)-documents])
#define CAP(doc) BUILTIN_CAP(doc)
#define OUTPUT_SIZE(doc) BUILTIN_OUTPUT_SIZE(doc)
#define OUTPUT(doc) BUILTIN_OUTPUT(doc)
#endif
#define TEXT(doc) BUILTIN_TEXT(doc)
/* x70_settings_runtime.not_saved's bits for one document. */
#define SAVE_FAILED(doc) (1<<((doc)-documents))
#define SECTIONS_LOST(doc) (1<<(DOCUMENTS+((doc)-documents)))
_Static_assert(2*DOCUMENTS<31,"two not_saved bits per document");
static void report_loss(struct document *doc)
{
    if(doc->loss_reported)return;
    doc->loss_reported=1;(void)__sync_fetch_and_or(&x70_settings_runtime.not_saved,SECTIONS_LOST(doc));
}

/* The next tick reads the document again. Changes made meanwhile stay. */
void FM_SettingsCard_readAgain(unsigned int document)
{
    struct document *doc=&documents[document];
    if(doc->state==UNLOADED)return;     /* nothing read yet */
    doc->read_delay=1;
    (void)x70_settings_schedule();
}
static void release_output(struct document *doc)
{
    if (output_owner == doc) output_owner = 0;
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    if (NAMED(doc) && output_block) {
        FM_SettingsPlatform_release(output_block);
        output_block = NULL;
        extended_output = NULL;
    }
#endif
}
static bool whole_document(const struct document *doc)
{
#ifdef XPP_SETTINGS_BUNDLE
    return NAMED(doc) || WHOLE(doc);
#else
    return NAMED(doc);
#endif
}
#ifdef SETTINGS_BORROWED_MEMORY
static bool workspace_kept;     /* json.c keeps its token workspace for a save */
static bool write_failed;       /* a write from document_output: stock may still read from it */
static void save_memory(void);
#endif
static FM_CriticalToken lock_tickets(void) { return FM_Critical_lock(&FM_settingsTicketLock); }
static void unlock_tickets(FM_CriticalToken token) { FM_Critical_unlock(&FM_settingsTicketLock, token); }

/* The caller holds the ticket lock and owns the captured revision. */
static bool settle_tickets(struct x70_settings_file *f, FM_SettingsMedium on,
                           FM_SettingsRevision revision, enum FM_SettingsFailure failure)
{
    bool settled=false;
    for(struct FM_NativeSettingsTicket *t=f->tickets;t;t=t->next){
        if(!FM_SettingsTicketCovered(&t->result,on,revision,failure))continue;
        t->result.state=failure?FM_SETTINGS_SAVE_FAILED:FM_SETTINGS_SAVE_SAVED;
        t->result.failure=failure;
        t->result.saved=failure?0:revision;
        settled=true;
    }
    return settled;
}
FM_EVENT_DEFINE(FM_SettingsChanged);
FM_EVENT_DEFINE(FM_SettingsSaved);
FM_NOTICE_EVENT_DEFINE(FM_SettingsRead);
static void notify_saved(const struct x70_settings_file *f)
{
    const struct FM_SettingsSaved event={f};
    FM_SettingsSaved_emit(&event);
}
static void notify_changed(const struct x70_settings_file *f)
{
    const struct FM_SettingsChanged event = { f };
    FM_SettingsChanged_emit(&event);
}
void FM_NativeSettingsPublish(struct x70_settings_file *f)
{
    FM_CriticalToken lock=lock_tickets();
    ++f->revision;
    unlock_tickets(lock);
    notify_changed(f);
}
#ifdef XPP_SETTINGS_BUNDLE_HEAP
#include "target/fm_settings_bundle_heap.h"
static int bundle_encoding;
/* The read's buffer: the whole capacity. */
static int bundle_text_ready(struct document *doc)
{
    char *t;
    if(bundle_text_slot.capacity>=BUNDLE_CAPACITY)return 1;
    if(!(t=bundle_heap_take(&bundle_text_slot,BUNDLE_CAPACITY)))return 0;
    bundle_text=doc->whole=t;t[0]=0;return 1;
}
static int bundle_output_ready(void)
{
    char *t;
    if(bundle_output_slot.capacity)return 1;
    if(!(t=bundle_heap_take(&bundle_output_slot,(BUNDLE_OUTPUT+BUNDLE_LINE-1u)&~(BUNDLE_LINE-1u))))return 0;
    bundle_output=t;return 1;
}
/* A save was written: its buffer (the card's new bytes) becomes the text; the old text is retired. */
static void bundle_adopt_output(struct document *doc)
{
    bundle_heap_retire(bundle_text_slot.block);
    bundle_text_slot.block=bundle_output_slot.block;bundle_text_slot.capacity=bundle_output_slot.capacity;bundle_text=doc->whole=bundle_output;
    bundle_output_slot.block=0;bundle_output_slot.capacity=0;bundle_output=0;
}
static void bundle_release(struct document *doc)
{
    bundle_heap_drop(&bundle_text_slot);bundle_heap_drop(&bundle_output_slot);bundle_text=bundle_output=doc->whole=0;bundle_encoding=bundle_heap_wait=0;
}
#endif

static struct document *document(const struct x70_settings_file *f)
{
    /* Unregistered direct codec callers have no enrolled owner yet. */
    if (f->registered) return &documents[f->document_index];
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    if (f->named_document) return &documents[BUILTIN_DOCUMENTS];
#endif
    return &documents[!strcmp(f->filename,"AF.JSN")];
}
static int decode_section(struct x70_settings_file *f,int (*decode)(const char *,int),
                          const char *text,int length)
{
    (void)f; /* The A7 logger compiles to nothing. */
    return FM_LOG_INT(f,decode,Callback_Decode,length,0,decode(text,length));
}

static void section_error(struct x70_settings_file *f,int error)
{
    f->io.errors++;
    f->io.last_error=error;
    FM_LOG(Settings_Error,f,error,Callback_Decode);
}

static bool owner_ready(const struct x70_settings_file *f)
{
    return !f->ready||FM_LOG_INT(f,f->ready,Callback_Query,0,0,f->ready());
}

int x70_settings_parse(struct x70_settings_file *f,int length){int n;if(length<0||length>=f->buffer_size)return -2;n=decode_section(f,f->decode,f->buffer,length);if(n<0)section_error(f,n);else{f->io.applied=n;FM_NativeSettingsPublish(f);}return n;}
int x70_settings_format(struct x70_settings_file *f){if(!f->encode)return -22;struct x70_json_writer w=X70_JSON_PRETTY_WRITER(f->buffer,f->buffer_size);int n=FM_LOG_INT(f,f->encode,Callback_Encode,0,0,f->encode(&w));if(n<0)FM_LOG(Settings_Error,f,n,Callback_Encode);return n<0?n:x70_json_finish(&w);}

/* x70_settings_play_window (x70_settings.h): a page open in PLAY saves its own changes there. They
 * waited for REC before and were lost when the camera was switched off from PLAY (X-T20, 2026-12-16).
 * A document not read yet (the camera was switched on in PLAY) is read there too, but only sections
 * with .play are applied: the others may change shooting settings and wait for the idle REC. */
static int idle_play(const struct document *doc)
{
    return (doc->state==UNLOADED||(doc->state==READY&&doc->valid))&&FM_SettingsGate_play();
}
/* 0 while a section of a document read in PLAY waits for REC. */
static int apply_now(const struct document *doc,const struct x70_settings_file *f)
{
    return !doc->read_in_play||f->registered!=1||f->play||FM_SettingsGate_idle();
}
#ifdef XPP_SETTINGS_SLICE
/* Target switch (card_compile_defines, since this source does not get the camera's header): the
 * settings timer runs in stock's software-timer dispatcher (prio 3, core 1) and holds off every
 * lower-priority core-1 task while it works; a 10-15 ms parse or decode there lost saclac's exposure handshake with calc (ERR_SYSTEM_HALT 0x901b after a photo). A tick
 * does one unit of document work: the document's one parse (the root and every owner's section,
 * x70_json_sections), one section's decode, or one step of a whole document's decode. While a unit
 * is left, a one-shot XPP_SETTINGS_SLICE_MS timer runs the next one; with none left (or during a
 * shot or menu window) only the periodic tick remains. */
#ifndef XPP_SETTINGS_APPLY_STEP
#define XPP_SETTINGS_APPLY_STEP 32
#endif
#define XPP_SETTINGS_SLICE_BYTES 2048
static const char *span_paths[1+X70_SETTINGS_MAX_FILES];
static int span_status[1+X70_SETTINGS_MAX_FILES],span_start[1+X70_SETTINGS_MAX_FILES],span_size[1+X70_SETTINGS_MAX_FILES];
static unsigned char span_owner[X70_SETTINGS_MAX_FILES];
/* A document's slicing state (settings_state.h). */
#define SLICES(doc) (FM_settingsSlices[(doc)-documents])
/* Document bytes this tick has parsed or decoded: sections are applied until XPP_SETTINGS_SLICE_BYTES
 * (the first one always), so a tick's work stays bounded while small sections finish together. */
static int slice_bytes;
static int slice_room(void){return slice_bytes<XPP_SETTINGS_SLICE_BYTES;}
/* 1 for a valid object document (spans current), -16 busy, negative when the text is invalid. */
static int compute_spans(struct document *doc)
{
    int i,k,n=1,status;
    span_paths[0]="";
    for(i=0;i<x70_settings_runtime.count;i++){
        if(document(x70_settings_runtime.files[i])!=doc)continue;
        span_owner[n-1]=(unsigned char)i;span_paths[n++]=x70_settings_runtime.files[i]->section;
    }
    SLICES(doc).current=0;slice_bytes+=doc->length;
    status=x70_json_sections(doc->text,doc->length,span_paths,n,span_status,span_start,span_size);
    if(status==-16)return -16;
    if(status<0||span_status[0]!=1)return status<0?status:-22;
    for(k=1;k<n;k++){
        i=span_owner[k-1];
        SLICES(doc).status[i]=span_status[k];SLICES(doc).start[i]=span_start[k];SLICES(doc).size[i]=span_size[k];
        SLICES(doc).current|=(owner_mask)1<<i;
    }
    return 1;
}
#endif
static int file_index(const struct x70_settings_file *f)
{
    int i;
    for(i=0;i<x70_settings_runtime.count;i++)if(x70_settings_runtime.files[i]==f)return i;
    return -1;
}
static int unsaved(const struct x70_settings_file *f){return READ(f->requested)>READ(f->completed)&&READ(f->requested)>READ(f->failed);}
static bool pending_on(const struct x70_settings_file *f, FM_SettingsMedium medium)
{
    FM_CriticalToken lock=lock_tickets();
    bool pending=unsaved(f)&&f->requested_medium==medium;
    unlock_tickets(lock);
    return pending;
}
/* A reload starts from the boot state: a section the new card cannot supply
 * returns to its defaults instead of keeping the previous card's values. */
static void reset_section(struct document *doc,struct x70_settings_file *f)
{
    if(!NAMED(doc)&&doc->reload&&!pending_on(f,doc->medium)&&decode_section(f,f->decode,"{}",2)>=0)
        FM_NativeSettingsPublish(f);
}
static void document_error(struct document *doc,int error)
{
    int i;doc->valid=0;doc->error=doc->load_error=error;
    for(i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];if(document(f)!=doc)continue;
        if(doc->refresh_owners&&!(doc->refresh_owners>>i&1))continue;
        f->registered=2;section_error(f,error);
        reset_section(doc,f);
    }
}
static void complete_refresh(struct document *doc)
{
    if(!doc->refresh_owners)return;
    doc->refresh_result=doc->valid?1:doc->load_error;
    for(int i=0;doc->refresh_result>0&&i<x70_settings_runtime.count;i++){
        const struct x70_settings_file *f=x70_settings_runtime.files[i];
        if((doc->refresh_owners>>i&1)&&f->io.applied<0)
            doc->refresh_result=f->io.applied;
    }
    doc->refresh_owners=0;
}
static int apply_section(struct document *doc,struct x70_settings_file *f)
{
    int start,length,status,n;
    bool merging=!NAMED(doc)&&pending_on(f,doc->medium);
    int (*decode)(const char *,int)=merging?f->merge_pending:f->decode;
    if(!NAMED(doc)&&!decode){f->registered=2;f->io.loads++;f->io.applied=f->io.last_error=0;return 1;}
    /* A whole document's owner decodes all of it; -16 (its parser busy) retries next tick. */
    if(whole_document(doc)){
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
        if(NAMED(doc)){
            if(output_owner||!output_ready(named_document->decode_workspace,true))return 0;
            output_owner=doc;
            n=named_document->decode(TEXT(doc),doc->length,OUTPUT(doc));
            release_output(doc);
        }else
#endif
        n=decode(TEXT(doc),doc->length);
#ifdef XPP_SETTINGS_SLICE
        slice_bytes=XPP_SETTINGS_SLICE_BYTES;           /* one decode step is the tick's unit */
#endif
        if(n==-16)return 0;
        f->registered=2;f->io.found=doc->size>0;f->io.applied=n;
        if(n<0){f->io.errors++;f->io.last_error=n;}
        else{f->io.last_error=0;if(f->applied)f->applied(n);if(merging)notify_changed(f);else FM_NativeSettingsPublish(f);}
        f->io.loads++;return 1;
    }
#ifdef XPP_SETTINGS_SLICE
    {
        int i=file_index(f);
        /* An owner the last parse did not cover (registered later, or the text changed): that parse
         * is this tick's unit; the owner is applied on the next one. */
        if(i<0)return 0;
        if(!(SLICES(doc).current>>i&1)){(void)compute_spans(doc);return 0;}
        status=SLICES(doc).status[i];start=SLICES(doc).start[i];length=SLICES(doc).size[i];
        slice_bytes+=status>0?length:2;
    }
#else
    status=x70_json_section(doc->text,doc->length,f->section,&start,&length);
    if(status==-16)return 0;
#endif
    n=status<0?status:decode_section(f,decode,status?doc->text+start:"{}",status?length:2);
    if(n==-16)return 0;
    f->registered=2;f->io.found=status>0;f->io.applied=n;
    if(n<0){section_error(f,n);reset_section(doc,f);}
    else {
        f->io.last_error=0;if(f->applied)FM_LOG_VOID(f,f->applied,Callback_Applied,n,1,f->applied(n));
        if(merging)notify_changed(f);else FM_NativeSettingsPublish(f);
    }
    f->io.loads++;return 1;
}
#ifdef XPP_SETTINGS_APPLY_STEP
/* Part of XPP_SETTINGS_SLICE: every section's apply parses the whole document again
 * (x70_json_section) and decodes it, inline in stock's software-timer dispatcher, which also clocks
 * the card task, the SD init timeout and the lamp. At most
 * XPP_SETTINGS_APPLY_STEP sections are applied per tick; the rest are applied on the next ticks
 * (apply_pending, before the card gate: no card I/O is involved). A reload's reset and a reread's
 * kept changes stay in force until the last one is applied. A section that waits for REC (apply_now)
 * is not pending: it must not hold back a save made in PLAY or keep the slice timer running. */
#define APPLY_STEP XPP_SETTINGS_APPLY_STEP
static int pending_apply(const struct document *doc)
{
    int i;
    for(i=0;i<x70_settings_runtime.count;i++)
        if((!doc->refresh_owners||(doc->refresh_owners>>i&1))&&
           document(x70_settings_runtime.files[i])==doc&&x70_settings_runtime.files[i]->registered==1&&
           apply_now(doc,x70_settings_runtime.files[i]))return 1;
    return 0;
}
#else
#define APPLY_STEP ((int)(~0u >> 1)) /* every section in one tick */
#endif
static int parse_document(struct document *doc)
{
    int i,start,length,status,applied=0;
    if(whole_document(doc))status=0;
#ifdef XPP_SETTINGS_SLICE
    /* load's parse found the root and the sections; a salvaged text is parsed again here. */
    else status=SLICES(doc).current?1:compute_spans(doc);
    (void)start;(void)length;
#else
    else status=x70_json_section(doc->text,doc->length,"",&start,&length);
#endif
    if(status==-16)return 0;
    if(status<0){document_error(doc,status);return 1;}
    doc->valid=1;doc->load_error=0;
    for(i=0;i<x70_settings_runtime.count&&applied<APPLY_STEP;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];
        if(doc->refresh_owners&&!(doc->refresh_owners>>i&1))continue;
#ifdef XPP_SETTINGS_SLICE
        if(!slice_room())break;
#endif
        if(!apply_now(doc,f))continue;
        if(document(f)==doc&&f->registered==1){if(!apply_section(doc,f))return 0;applied++;}
    }
    return 1;
}
/* A damaged document (a torn write, a stale tail after the closing brace,
 * an oversized file) keeps what still parses: the first whole top-level
 * object, else its complete top-level members. Sections cut off load their
 * defaults, and the user is told; no candidate leaves "{}". 0 when done, -16
 * while parsing is busy: the text is already cut then, so the loss is reported
 * before the cut. */
static int salvage(struct document *doc)
{
    char *t=doc->text;int limit=doc->length,i,depth,quoted,escaped,cut,start,length,status;
    for(;;){
        depth=quoted=escaped=0;cut=-1;
        for(i=0;i<limit;i++){
            char c=t[i];
            if(quoted){if(escaped)escaped=0;else if(c=='\\')escaped=1;else if(c=='"')quoted=0;continue;}
            if(c=='"')quoted=1;
            else if(c=='{'||c=='[')depth++;
            else if(c=='}'||c==']'){if(--depth<=0){if(!depth)cut=i;break;}}
            else if(c==','&&depth==1)cut=i;
        }
        if(cut<=0)break;
        if(t[cut]==',')report_loss(doc);
        t[cut]='}';t[cut+1]=0;
        status=x70_json_section(t,cut+1,"",&start,&length);
        if(status==-16)return -16;
        if(status>=0){doc->length=cut+1;x70_settings_runtime.salvaged++;
#ifdef XPP_SETTINGS_SLICE
            SLICES(doc).current=0;
#endif
            return 0;}
        limit=cut;
    }
    report_loss(doc);strcpy(t,"{}");doc->length=2;x70_settings_runtime.salvaged++;
#ifdef XPP_SETTINGS_SLICE
    SLICES(doc).current=0;
#endif
    return 0;
}
/* Open the bytes prepared by the read. Return 0 while parsing is busy and
 * 1 once the load has finished. */
static int load(struct document *doc)
{
    int start,length,status;
    if(NAMED(doc)){
        if(doc->size>=CAP(doc)-1){document_error(doc,-27);return 1;}
        if(doc->salvaged){document_error(doc,-22);return 1;}
        return parse_document(doc);
    }
#ifdef XPP_SETTINGS_BUNDLE
    /* No root parse (the token pool is for SETTINGS.JSN's size): the owner validates every element.
     * An oversized bundle loads what it holds and refuses saves (partial), so nothing is cut. */
    if(WHOLE(doc)){
        doc->partial=doc->size>=BUNDLE_CAPACITY-1;return parse_document(doc);}
#endif
#ifdef XPP_SETTINGS_SLICE
    status=compute_spans(doc);(void)start;(void)length;
#else
    status=x70_json_section(doc->text,doc->length,"",&start,&length);
#endif
    if(status==-16)return 0;
    doc->partial=doc->size>=CAPACITY-1;
    if(status<0){
        if(salvage(doc))return 0;
        doc->salvaged=1;
    }
    return parse_document(doc);
}
/* Paths are owned by mods. A shared parent is emitted once; each leaf streams
 * directly into the document writer. Registration rejects overlapping owners.
 * Only what differs from the defaults is stored: codecs omit default fields
 * and an empty object (all defaults) is left out, as a missing key loads the
 * defaults. A section that fails to encode or no longer fits is rolled back
 * and keeps its previous text if that fits; its owner's save fails. */
/* Match the decoded key against the registered paths. */
static int owned_key(const struct document *doc,const char *prefix,size_t offset,const char *key,int n)
{
    char decoded[128];
    n=FM_JsonDecodeString(key,n,decoded,sizeof decoded);
    if(n<0)return 0;
    int i;
    for(i=0;i<x70_settings_runtime.count;i++){
        const struct x70_settings_file *f=x70_settings_runtime.files[i];
        if(document(f)!=doc||strncmp(f->section,prefix,offset))continue;
        if(!strncmp(f->section+offset,decoded,(size_t)n)&&(!f->section[offset+n]||f->section[offset+n]=='.'))return 1;
    }
    return 0;
}
static void copy_raw(struct x70_json_writer *w,const char *text,int length)
{
    int pretty=w->pretty;
    w->pretty=0;
    x70_json_raw(w,text,length);
    w->pretty=pretty;
}
static int previous_section(const struct document *doc,const char *path,int *start,int *length)
{
    int status=x70_json_section(doc->text,doc->length,path,start,length);
    /* The section helper returns the body of a string token. */
    if(status>0&&*start>0&&doc->text[*start-1]=='"'&&doc->text[*start+*length]=='"'){
        --*start;
        *length+=2;
    }
    return status;
}
struct unknown_members {
    struct document *doc;
    struct x70_json_writer *writer;
    const char *prefix;
    size_t offset;
    int first;
};

/* Preserve the original key spelling, colon spacing, and value bytes. */
static int keep_member(void *context,const char *key,int key_length,int length)
{
    struct unknown_members *members=context;
    struct x70_json_writer *w=members->writer;
    if(owned_key(members->doc,members->prefix,members->offset,key,key_length))return 0;
    if(!members->first)x70_json_text(w,",");
    w->pending=0;
    copy_raw(w,key-1,length);
    members->first=0;
    return w->error?-28:0;
}

static int keep_unknown(struct document *doc,struct x70_json_writer *w,const char *prefix,size_t offset,int first)
{
    struct unknown_members members={doc,w,prefix,offset,first};
    /* Without the trailing dot. An empty prefix selects the root. */
    return x70_json_members(doc->text,doc->length,prefix,offset?(int)offset-1:0,keep_member,&members);
}
static int encode_save(struct x70_settings_file *f,struct x70_json_writer *w)
{
    const struct FM_NativeSettingsCapture *capture=f->capture;
    if(capture)return FM_LOG_INT(f,capture->encode,Callback_Encode,0,0,capture->encode(capture->writing,w));
    return FM_LOG_INT(f,f->encode,Callback_Encode,0,0,f->encode(w));
}
/* A registered path's component: its characters need no escape. */
static void section_key(struct x70_json_writer *w,const char *key,int n)
{
    x70_json_text(w,"\"");x70_json_raw(w,key,n);x70_json_text(w,"\":");
}
/* The sections below `prefix`, the first `offset` characters of a registered
 * path with its last dot. One level runs per path component on the stock timer
 * task's 3 KiB stack, so it names keys and prefixes in the registered paths
 * and holds no copy of them. */
static int emit_sections(struct document *doc,struct x70_json_writer *w,const char *prefix,size_t offset)
{
    int i,j,first=1,value,start,length;struct x70_json_writer mark;
    x70_json_text(w,"{");
    for(i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];const char *tail,*dot;int n;
        if(document(f)!=doc||strncmp(f->section,prefix,offset))continue;
        tail=f->section+offset;dot=strchr(tail,'.');n=dot?(int)(dot-tail):(int)strlen(tail);
        for(j=0;j<i;j++){
            struct x70_settings_file *previous=x70_settings_runtime.files[j];
            if(document(previous)==doc&&!strncmp(previous->section,prefix,offset)&&!strncmp(previous->section+offset,tail,n)&&(!previous->section[offset+n]||previous->section[offset+n]=='.'))break;
        }
        if(j<i)continue;
        mark=*w;
        if(!first)x70_json_text(w,",");
        const int key_length=n;
        section_key(w,tail,key_length);value=w->length;
        if(dot){
            n=emit_sections(doc,w,f->section,offset+(size_t)n+1);
            if(n<0)return n;
        }
        else if(!doc->captured[i]){
            int found=previous_section(doc,f->section,&start,&length);
            if(!found){*w=mark;continue;}
            if(found<0)return found;
            copy_raw(w,doc->text+start,length);
            if(w->error)return -28;
            first=0;continue;
        }
        else {
            n=encode_save(f,w);
            if(n==-16)return n;
            if(n<0)FM_LOG(Settings_Error,f,n,Callback_Encode);
        }
        /* A group is only refused by the writer: its children were checked
         * against the soft limit, and RESERVE holds its closing brace. */
        if(n>=0&&!w->error&&(dot||w->length<=w->capacity-RESERVE)){
            if(w->length-value==2&&w->out[value]=='{')*w=mark;else first=0;
            continue;
        }
        const bool capacity=w->error||n==-28||w->length>w->capacity-RESERVE;
        if(capacity)doc->full=1;
        *w=mark;
        if(dot){
            /* Never drop a group silently: every owner in it fails. */
            for(j=0;j<x70_settings_runtime.count;j++)
                if(document(x70_settings_runtime.files[j])==doc&&!strncmp(x70_settings_runtime.files[j]->section,f->section,offset+(size_t)key_length+1)){
                    doc->dropped|=(owner_mask)1<<j;
                    if(capacity)doc->capacity_failed|=(owner_mask)1<<j;
                }
            continue;
        }
        doc->dropped|=(owner_mask)1<<i;
        if(capacity)doc->capacity_failed|=(owner_mask)1<<i;
        int found=previous_section(doc,f->section,&start,&length);
        if(found<0)return found;
        if(found>0){
            if(!first)x70_json_text(w,",");
            section_key(w,tail,key_length);copy_raw(w,doc->text+start,length);
            if(w->error)return -28;
            first=0;
        }
    }
    int status=keep_unknown(doc,w,prefix,offset,first);
    if(status<0)return status;
    x70_json_text(w,"}");return w->error?-28:0;
}
/* The file's bytes: the document, then newlines up to the file's current size
 * (an in-place write leaves no old tail and never shortens the file). Returns
 * the file length. */
static int padded_length(const struct document *doc,char *out,int length,int limit)
{
    while(length<doc->size&&length<limit)out[length++]='\n';
    out[length]=0;
    return length;
}
static int format_document(struct document *doc)
{
    struct x70_json_writer w=X70_JSON_PRETTY_WRITER(document_output,LIMIT+1);int length;
    if(!doc->valid)return -22;
    if(whole_document(doc)){
        /* The one owner writes the whole text (compact); -16 retries on the next tick. */
        char *output=OUTPUT(doc);
#ifdef XPP_SETTINGS_BUNDLE_HEAP
        if(!output)return -16;
#endif
        struct x70_json_writer whole=X70_JSON_WRITER(output,CAP(doc)-1);int i,n=-22;
        if(doc->partial)return -27;
        doc->dropped=doc->capacity_failed=doc->full=0;
        for(i=0;i<x70_settings_runtime.count;i++)if(document(x70_settings_runtime.files[i])==doc){
            struct x70_settings_file *owner=x70_settings_runtime.files[i];
            n=NAMED(doc)&&owner->io.applied<0?owner->io.applied:encode_save(owner,&whole);
            break;
        }
        if(n<0)return n;
        length=x70_json_finish(&whole);if(length<0)return -28;
        return padded_length(doc,OUTPUT(doc),length,CAP(doc)-2);
    }
    if(doc->partial)return -28;
    doc->dropped=doc->capacity_failed=doc->full=0;
    length=emit_sections(doc,&w,"",0);if(length<0)return length;
    length=x70_json_finish(&w);if(length<0)return -28;
    return padded_length(doc,document_output,length,LIMIT);
}
static void result(struct document *doc,int status,enum FM_SettingsFailure failure)
{
    int i,own;bool raised=false;release_output(doc);doc->error=status;
    if(!status){
        doc->save_reported=doc->loss_reported=0;
        (void)__sync_fetch_and_and(&x70_settings_runtime.not_saved,~SAVE_FAILED(doc));
    }else if(failure==FM_SETTINGS_STORAGE&&!doc->save_reported){
        doc->save_reported=1;raised=true;
        (void)__sync_fetch_and_or(&x70_settings_runtime.not_saved,SAVE_FAILED(doc));
    }
#ifdef XPP_SETTINGS_SLICE
    SLICES(doc).current=0;
#endif
    FM_Log_write(SettingsSave_End,FM_LOG_PTR(NAME(doc)),(unsigned int)status,JOB(doc).length,0,doc->save_sequence);
    /* Written, but some sections did not fit: show SETTINGS FULL once. */
    if(!status&&doc->full&&!x70_settings_runtime.full)x70_settings_runtime.full=1;
    for(i=0;i<x70_settings_runtime.count;i++)if(doc->captured[i]){
        struct x70_settings_file *f=x70_settings_runtime.files[i];
        enum FM_SettingsFailure reason=failure;
        own=status;
        if(!status&&(doc->dropped>>i&1)){
            reason=(doc->capacity_failed>>i&1)?FM_SETTINGS_CAPACITY:FM_SETTINGS_CODEC;
            own=reason==FM_SETTINGS_CAPACITY?-28:-22;
        }
        FM_CriticalToken lock=lock_tickets();
        f->io.last_error=own;f->io.status=own;
        if(f->requested<=doc->captured[i])f->save_failure=reason;
        if(own){
            if(f->failed<doc->captured[i])f->failed=doc->captured[i];
            f->io.errors++;
        }else{f->completed=doc->captured[i];f->io.saves++;if(f->requested==f->completed)f->io.save_request=0;}
        bool settled=settle_tickets(f,doc->medium,doc->captured[i],reason);
        unlock_tickets(lock);
        if(settled||raised)notify_saved(f);
        raised=false;
    }doc->state=READY;doc->watchdog=0;
}
/* The caller holds the ticket lock for this owner's pending revision. */
static bool fail_pending_save(struct x70_settings_file *f,enum FM_SettingsFailure failure)
{
    f->failed=f->requested;
    f->io.errors++;
    f->io.last_error=f->io.status=failure==FM_SETTINGS_STALE_MEDIUM?-19:failure==FM_SETTINGS_STORAGE?-5:-22;
    f->save_failure=failure;
    return settle_tickets(f,f->requested_medium,f->requested,failure);
}
/* The card that supplied the text is gone. Its owners load again from the
 * next card; requests still unwritten were changes for the removed card, so
 * they fail instead of reaching another card. Later requests wait for the
 * reload, as requests before the first load do. */
static void unload(struct document *doc)
{
    int i,failed=0;
    FM_SettingsCard_forgetContent(INDEX(doc));
    release_output(doc);
    doc->state=UNLOADED;doc->valid=doc->salvaged=0;doc->length=doc->size=doc->exact=0;
#ifdef XPP_SETTINGS_BUNDLE_HEAP
    if(WHOLE(doc))bundle_release(doc);else      /* the card's text and buffers go back to the heap */
#endif
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    if(NAMED(doc)){
        if(named_text_block)FM_SettingsPlatform_release(named_text_block);
        named_text_block=NULL;doc->text=NULL;
    }else
#endif
    if(TEXT(doc))TEXT(doc)[0]=0;
    doc->error=doc->load_error=0;doc->watchdog=0;doc->save_reported=doc->loss_reported=0;
    doc->removed=0;doc->reload=1;doc->read_retries=doc->read_delay=doc->rereading=0;
    if(doc->refresh_owners){doc->refresh_result=-19;doc->refresh_owners=0;}
    for(i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];if(document(f)!=doc)continue;
        doc->captured[i]=0;if(f->registered==2)f->registered=1;
        FM_CriticalToken lock=lock_tickets();
        bool settled=false;
        if(unsaved(f)&&f->requested_medium==doc->medium){
            settled=fail_pending_save(f,FM_SETTINGS_STALE_MEDIUM);
            failed++;
        }
        unlock_tickets(lock);
        if(settled)notify_saved(f);
    }
    doc->medium=0;
    (void)failed;
    FM_LOG(SettingsUnload,NAME(doc),failed,0);
}
#ifdef XPP_SETTINGS_BUNDLE_HEAP
/* Each tick of the bundle: a block the ui task took after the need passed is retired; with no read,
 * save or decode in progress the write buffer is retired and the text moved into a block of
 * its own size (a whole 64 KB block only for the next read). */
static void bundle_heap_tick(struct document *doc)
{
    int i;unsigned int need;void *b;
    if(bundle_heap_backoff)bundle_heap_backoff--;
    /* A post the ui task never ran (dropped as stale) must not hold every later one off: post again after ~6 s. */
    if(bundle_heap_posted&&++bundle_heap_post_age>20){bundle_heap_posted=0;if(bundle_text_slot.want||bundle_output_slot.want)bundle_heap_post();}
    if((b=bundle_text_slot.fresh)&&!bundle_text_slot.want){bundle_text_slot.fresh=0;bundle_heap_retire(b);}
    if((b=bundle_output_slot.fresh)&&!bundle_output_slot.want){bundle_output_slot.fresh=0;bundle_heap_retire(b);}
    if(bundle_encoding||output_owner==doc||(doc->state!=READY&&doc->state!=UNLOADED))return;
    for(i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];
        if(document(f)==doc&&(f->registered==1||unsaved(f)))return;
    }
    if(bundle_output_slot.block||bundle_output_slot.want||bundle_output_slot.fresh){bundle_heap_drop(&bundle_output_slot);bundle_output=0;}
    if(doc->state!=READY||!doc->valid||!bundle_text_slot.block)return;
    need=((unsigned int)doc->length+BUNDLE_LINE)&~(BUNDLE_LINE-1u);     /* the text and its 0, whole lines */
    if(bundle_text_slot.capacity-(int)need<4096){if(bundle_text_slot.want){bundle_text_slot.want=0;}return;}
    b=bundle_text_slot.fresh;
    if(b&&bundle_text_slot.fresh_size>=need&&(int)bundle_text_slot.fresh_size<bundle_text_slot.capacity){
        char *t=bundle_heap_aligned(b);
        bundle_text_slot.want=0;__sync_synchronize();bundle_text_slot.fresh=0;
        memcpy(t,bundle_text,(unsigned int)doc->length+1u);
        bundle_heap_retire(bundle_text_slot.block);bundle_text_slot.block=b;bundle_text_slot.capacity=(int)need;bundle_text=doc->whole=t;
        return;
    }
    if(b){bundle_text_slot.fresh=0;bundle_heap_retire(b);}
    if(bundle_text_slot.refused){bundle_text_slot.refused=0;bundle_text_slot.want=0;bundle_heap_backoff=BUNDLE_HEAP_BACKOFF;x70_settings_heap[1]++;return;}
    /* Asked for the text's size now (a save since the last ask may have changed it). */
    if(!bundle_heap_backoff&&bundle_text_slot.want!=need){bundle_text_slot.want=need;bundle_heap_post();}
}
#endif
int x70_settings_inflight(void)
{
    for(int i=0;i<DOCUMENTS;i++)
        if(documents[i].state==READING||documents[i].state==WRITING||
           JOB(&documents[i]).state==FM_SETTINGS_CARD_BUSY)return 1;
    return 0;
}
/* The step that captures the changed sections and starts their write. A step
 * of its own frame: a load decodes sections and a save encodes them, each deep
 * on the stock timer task's 3 KiB stack, and neither needs the other's. */
static void __attribute__((noinline)) save_document(struct document *doc)
{
    int i,dirty=0,length;
    /* Saves wait for a pending reread instead of failing on the invalid text. */
    if(!doc->valid&&doc->read_delay)return;
    for(i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];doc->captured[i]=0;
        if(document(f)!=doc||!apply_now(doc,f))continue;     /* its file values are not in yet */
        FM_CriticalToken lock=lock_tickets();
        bool settled=false;
        if(unsaved(f)){
            enum FM_SettingsFailure failure=FM_SETTINGS_SUCCESS;
            if(f->requested_medium!=doc->medium)failure=FM_SETTINGS_STALE_MEDIUM;
            else if(!f->capture&&f->revision!=f->requested)failure=FM_SETTINGS_STALE_REVISION;
            if(failure){
                settled=fail_pending_save(f,failure);
            }else{
                doc->captured[i]=f->requested;dirty=1;
                if(f->capture)memcpy(f->capture->writing,f->capture->queued,f->capture->size);
            }
        }
        unlock_tickets(lock);
        if(settled)notify_saved(f);
    }
    if(!dirty)return;
#ifdef XPP_SETTINGS_BUNDLE_HEAP
    if(WHOLE(doc)&&!bundle_output_ready()){for(i=0;i<x70_settings_runtime.count;i++)doc->captured[i]=0;return;}  /* next tick */
#endif
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    if(NAMED(doc)&&!output_ready(OUTPUT_SIZE(doc),false)){
        for(i=0;i<x70_settings_runtime.count;i++)doc->captured[i]=0;
        return;
    }
#endif
#ifdef SETTINGS_BORROWED_MEMORY
    if(!NAMED(doc))save_memory();
    if(!NAMED(doc)&&!(document_output&&workspace_kept)){
        for(i=0;i<x70_settings_runtime.count;i++)doc->captured[i]=0;
        return;
    }
#endif
    doc->save_sequence=FM_LOG(SettingsSave_Begin,NAME(doc),0,0);
    length=format_document(doc);
#ifdef XPP_SETTINGS_BUNDLE_HEAP
    if(WHOLE(doc))bundle_encoding=length==-16;
#endif
    if(length==-16){
        release_output(doc);
        for(i=0;i<x70_settings_runtime.count;i++)doc->captured[i]=0;
#ifdef XPP_SETTINGS_SLICE
        SLICES(doc).encoding=1;
#endif
        return;
    }
    if(length<0){result(doc,length,length==-28||length==-27?FM_SETTINGS_CAPACITY:FM_SETTINGS_CODEC);return;}
    FM_CriticalToken lock=lock_tickets();
    for(i=0;i<x70_settings_runtime.count;i++){
        const struct x70_settings_file *f=x70_settings_runtime.files[i];
        if(doc->captured[i]&&!f->capture&&f->revision!=doc->captured[i])break;
    }
    unlock_tickets(lock);
    if(i<x70_settings_runtime.count){release_output(doc);return;}
    const enum FM_SettingsCardMedium medium=FM_SettingsCard_check(doc->medium);
    if(medium==FM_SETTINGS_CARD_CLOSED){        /* closed or being compared: next tick */
        release_output(doc);
        for(i=0;i<x70_settings_runtime.count;i++)doc->captured[i]=0;
        return;
    }
    if(medium!=FM_SETTINGS_CARD_HELD){
        result(doc,-19,FM_SETTINGS_STALE_MEDIUM);
        unload(doc);return;
    }
    /* Nothing changed: the file already holds these bytes, so the save is done
     * without touching the SD card. After a failed save that is not certain. */
    if(JOB(doc).state!=FM_SETTINGS_CARD_FAILED&&doc->exact&&!doc->salvaged&&length==doc->size&&!memcmp(OUTPUT(doc),TEXT(doc),(size_t)length)){
        FM_Log_write(SettingsSave_End,FM_LOG_PTR(NAME(doc)),0,0,0,doc->save_sequence);
        result(doc,0,FM_SETTINGS_SUCCESS);return;
    }
    output_owner=doc;
    FM_SettingsCard_knowContent(INDEX(doc),OUTPUT(doc),length,TEXT(doc),doc->exact?doc->size:0);
    /* TEXT is the file only while `exact`; without it a refused save has nothing to put back. */
    int issued=FM_SettingsCard_write(INDEX(doc),doc->medium,NAME(doc),OUTPUT(doc),length,
                                     doc->exact&&!doc->salvaged?TEXT(doc):0,doc->size);
    if(!issued)doc->state=WRITING;
    else{release_output(doc);FM_Log_write(SettingsSave_End,FM_LOG_PTR(NAME(doc)),(unsigned int)-16,0,0,doc->save_sequence);}
}
static void tick_document(struct document *doc)
{
    int i,length;
    /* One copy: each JOB() call takes a struct's room on this small stack. */
    struct FM_SettingsCardJob job=JOB(doc);
#ifdef XPP_SETTINGS_BUNDLE_HEAP
    if(WHOLE(doc))bundle_heap_tick(doc);
#endif
#ifdef XPP_SETTINGS_SLICE
    SLICES(doc).encoding=0;
#endif
    /* Any removal since the read, even one followed by a new card before
     * this tick, means the text and pending writes belong to another card. */
    if((doc->state!=UNLOADED||doc->refresh_owners)&&FM_SettingsCard_epoch()!=doc->epoch)doc->removed=1;
    if(doc->state==WRITING&&job.interrupted&&!doc->removed){
        /* Stock closed storage during the write. The output buffer stays until
         * the same SD card is mounted again; then the changes are written again. */
        if(!FM_SettingsCard_ready())return;
        FM_SettingsCard_forgetContent(INDEX(doc));
        release_output(doc);
        for(i=0;i<x70_settings_runtime.count;i++)doc->captured[i]=0;
        if(doc->size<job.length)doc->size=job.length;     /* the cut write may have grown the file */
        doc->exact=0;doc->state=READY;
        FM_Log_write(SettingsSave_End,FM_LOG_PTR(NAME(doc)),(unsigned int)job.status,0,0,doc->save_sequence);
    }
    if(doc->state==READING||doc->state==WRITING){
        if(job.state==FM_SETTINGS_CARD_BUSY){
            FM_SettingsCard_poll();
            job=JOB(doc);
            if(job.state!=FM_SETTINGS_CARD_BUSY)goto settled;
            /* Do not release a live callback context on timeout. */doc->watchdog++;return;}
settled:
        if(doc->state!=WRITING&&doc->removed){
            FM_Log_write(SettingsLoad_End,FM_LOG_PTR(NAME(doc)),(unsigned int)-19,0,0,doc->load_sequence);
            unload(doc);return;
        }
        if(doc->state!=WRITING){
            int error=0;
            if(job.state==FM_SETTINGS_CARD_DONE){
                /* A save torn by a power loss leaves new bytes, then old ones: load's
                 * parse refuses it and salvage keeps the whole sections. */
                doc->length=doc->size=job.length;doc->read_complete=1;doc->exact=1;
            }else if(job.status==6){
                /* Stock maps filesystem 7/8 to public missing-entry 6. */
                strcpy(TEXT(doc),"{}");doc->length=2;doc->size=doc->exact=0;doc->read_complete=1;
            }else error=job.status?job.status:-5;
            if(error){
                document_error(doc,error);
                if(error!=-27&&!doc->refresh_owners){
                    if(doc->read_retries<READ_RETRIES)doc->read_delay=2<<doc->read_retries++;
                    /* Saves wait for the slow reread on X100F 2.12. */
                    else if(FM_SettingsCard_slowReread())doc->read_delay=FM_SettingsCard_slowReread();
                }
            }else if(doc->read_complete&&load(doc)!=1)return;
            FM_Log_write(SettingsLoad_End,FM_LOG_PTR(NAME(doc)),(unsigned int)doc->error,doc->valid&&!doc->size,0,doc->load_sequence);
            doc->state=READY;
            if(doc->valid&&doc->exact&&!doc->salvaged)FM_SettingsCard_knowContent(INDEX(doc),TEXT(doc),doc->length,0,0);
#ifdef XPP_SETTINGS_APPLY_STEP
            if(doc->valid&&pending_apply(doc))return;   /* apply_pending finishes, then clears these */
#endif
            complete_refresh(doc);doc->reload=doc->rereading=0;return;
        }
#ifdef SETTINGS_BORROWED_MEMORY
        if(!NAMED(doc)&&job.state!=FM_SETTINGS_CARD_DONE)write_failed=true;
#endif
        if(job.state==FM_SETTINGS_CARD_DONE&&!doc->removed){
            length=job.length;
#ifdef XPP_SETTINGS_BUNDLE_HEAP
            if(WHOLE(doc))bundle_adopt_output(doc);else     /* the written bytes are the text */
#endif
            memcpy(TEXT(doc),OUTPUT(doc),length);
            doc->size=doc->length=length;TEXT(doc)[length]=0;doc->exact=1;doc->salvaged=0;
            FM_SettingsCard_knowContent(INDEX(doc),TEXT(doc),length,0,0);
            result(doc,0,FM_SETTINGS_SUCCESS);
        }
        else result(doc,job.status?job.status:-5,doc->removed?FM_SETTINGS_STALE_MEDIUM:
                    job.writes_refused?FM_SETTINGS_WRITES_REFUSED:FM_SETTINGS_STORAGE);
        if(doc->removed)unload(doc);
        return;
    }
    if(doc->removed){unload(doc);return;}
    if(doc->state==READY&&doc->refresh_owners&&!doc->rereading){
        for(i=0;i<x70_settings_runtime.count;i++)
            if(doc->refresh_owners>>i&1)x70_settings_runtime.files[i]->registered=1;
        doc->state=UNLOADED;doc->rereading=1;doc->read_retries=doc->read_delay=0;
    }
    if(doc->state==READY&&doc->read_delay&&!--doc->read_delay){
        /* Reread: owners are applied from the text that arrives, except those
         * with changes made meanwhile. */
        for(i=0;i<x70_settings_runtime.count;i++){
            struct x70_settings_file *f=x70_settings_runtime.files[i];
            if(document(f)==doc&&f->registered==2)f->registered=1;
        }
        doc->state=UNLOADED;doc->rereading=1;
    }
#ifdef XPP_SETTINGS_APPLY_STEP
    /* Sections a load left for later ticks: no card I/O, so not behind the card gate. */
    if(doc->state==READY&&doc->valid&&pending_apply(doc)){
        int applied=0;
        for(i=0;i<x70_settings_runtime.count&&applied<APPLY_STEP;i++){
            struct x70_settings_file *f=x70_settings_runtime.files[i];
            if(doc->refresh_owners&&!(doc->refresh_owners>>i&1))continue;
#ifdef XPP_SETTINGS_SLICE
            if(applied&&!slice_room())break;
#endif
            if(document(f)==doc&&f->registered==1&&apply_now(doc,f)){
                if(!owner_ready(f))continue;
                if(!apply_section(doc,f))return;applied++;
            }
        }
        if(!pending_apply(doc)){complete_refresh(doc);doc->reload=doc->rereading=0;}
        return;
    }
#else
    /* Text in hand needs no SD card: once the overlays are loaded
     * (x70_settings_boot_done), each ready owner still waiting is applied. */
    if(doc->state==READY&&doc->valid&&x70_settings_runtime.booted){
        for(i=0;i<x70_settings_runtime.count;i++){
            struct x70_settings_file *f=x70_settings_runtime.files[i];
            if(document(f)!=doc||f->registered!=1||!apply_now(doc,f))continue;
            if(!owner_ready(f))continue;
            if(!apply_section(doc,f))return;
        }
    }
#endif
    if(doc->state==READY) {
        int pending=0;
        for(i=0;i<x70_settings_runtime.count;i++) {
            struct x70_settings_file *f=x70_settings_runtime.files[i];
            if(document(f)==doc && (f->registered==1 || unsaved(f))) {pending=1;break;}
        }
        /* A clean, loaded document has no I/O or readiness work. Do not
         * poll every owner's ready callback or rebuild the capture list. */
        if(!pending)return;
    }
    /* Removal drain: a job in flight finishes above; nothing new starts. */
    if(x70_settings_draining)return;
#ifdef FM_SETTINGS_READ_IN_MENU
    if(!FM_SettingsCard_ready()||!(whole_document(doc)&&doc->state==UNLOADED?FM_SettingsGate_read():FM_SettingsGate_idle()||idle_play(doc))||FM_SettingsCard_busy()||output_owner)return;
#else
    if(!FM_SettingsCard_ready()||!(FM_SettingsGate_idle()||idle_play(doc))||FM_SettingsCard_busy()||output_owner)return;
#endif
    for(i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];
        if(doc->refresh_owners&&!(doc->refresh_owners>>i&1))continue;
        if(document(f)==doc&&apply_now(doc,f)&&!owner_ready(f))return;
    }
#ifdef XPP_SETTINGS_BUNDLE_HEAP
    if(doc->state==UNLOADED&&WHOLE(doc)&&!bundle_text_ready(doc))return;    /* the read's buffer: next tick */
#endif
    if(doc->state==UNLOADED){
        if(!doc->refresh_owners){
            doc->epoch=FM_SettingsCard_epoch();
            doc->medium=FM_SettingsCard_medium();
            if(!doc->medium||FM_SettingsCard_epochSeen()!=doc->epoch)return;
        }
        doc->read_complete=doc->salvaged=0;
        doc->read_in_play=FM_SettingsGate_inPlay();
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
        if(NAMED(doc)&&!named_text_ready(doc))return;
#endif
        FM_SettingsCard_forgetContent(INDEX(doc));
        if(!FM_SettingsCard_read(INDEX(doc),NAME(doc),TEXT(doc),CAP(doc))){
            doc->load_sequence=FM_LOG(SettingsLoad_Begin,NAME(doc),0,0);doc->state=READING;
        }
        return;
    }
    for(i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];
        if(document(f)==doc&&f->registered==1&&apply_now(doc,f)){
            if(doc->valid){if(!apply_section(doc,f))return;}
            else {f->registered=2;f->io.last_error=doc->error;f->io.errors++;}
        }
    }
    save_document(doc);
}
void x70_settings_tick(struct x70_settings_file *f)
{
    struct document *doc=document(f);int i;tick_document(doc);
    const struct FM_SettingsCardJob job=JOB(doc);
    for(i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *owner=x70_settings_runtime.files[i];if(document(owner)!=doc)continue;
        owner->io.ticks++;owner->io.state=doc->state;owner->io.status=job.status;
        owner->io.handle=job.handle;owner->io.bytes=job.length;
        owner->io.length=doc->state==WRITING?job.length:doc->length;
        owner->io.captured_generation=(int)doc->captured[i];owner->io.busy_ticks=doc->watchdog;
    }
}
#ifdef XPP_SETTINGS_SLICE
static volatile int slice_armed;
/* Units left that need no card I/O: a read text still being parsed or decoded, or sections to apply. */
static int slice_left(void)
{
    int i;
    for(i=0;i<DOCUMENTS;i++){
        const struct document *doc=&documents[i];
        if(doc->state==READING&&JOB(doc).state!=FM_SETTINGS_CARD_BUSY&&JOB(doc).state!=FM_SETTINGS_CARD_IDLE
#ifdef XPP_SETTINGS_BUNDLE_HEAP
           &&!(WHOLE(doc)&&bundle_heap_wait)       /* waiting for the ui task's block: the periodic tick asks again */
#endif
          )return 1;
        if(doc->state==READY&&SLICES(doc).encoding)return 1;
#ifdef XPP_SETTINGS_APPLY_STEP
        if(doc->state==READY&&doc->valid&&pending_apply(doc))return 1;
#endif
    }
    return 0;
}
static void slice(void){slice_armed=0;x70_settings_run();}
#ifdef XPP_THUMB_MODS
/* This source may link as data text: the slice timer's callback gets an entry (include/xpp_stock_entry.h). */
static __typeof__(slice) xpp_stock_callback_slice __attribute__((alias("slice"), used));
#endif
#endif
static int boot_loading(void);
static int begin_run(void)
{
    if(!FM_SettingsGate_begin())return 0;
#ifdef XPP_SETTINGS_SLICE
    slice_bytes=0;
#endif
    return 1;
}
static void run_documents(int completed_only)
{
    for(int i=0;i<DOCUMENTS;i++){
        const struct document *doc=&documents[i];
        if(completed_only&&
           ((doc->state!=READING&&doc->state!=WRITING)||
            JOB(doc).state==FM_SETTINGS_CARD_BUSY||JOB(doc).state==FM_SETTINGS_CARD_IDLE))continue;
        for(int j=0;j<x70_settings_runtime.count;j++)
            if(document(x70_settings_runtime.files[j])==doc){
                x70_settings_tick(x70_settings_runtime.files[j]);break;
            }
    }
}
#ifdef SETTINGS_BORROWED_MEMORY
/* What a save needs from the heap is taken on the first run after a change, not when the write
 * starts, and kept until no save is pending: a save waits while the camera is not idle, or for power
 * off, and the heap may have nothing left by then. What it refuses is asked for again on every run. */
static void save_memory(void)
{
    if (FM_NativeSettingsSavePending()) {
        if (!document_output) {
            document_output_block = FM_SettingsPlatform_allocate(CAPACITY + 63u);
            if (document_output_block) document_output = aligned_buffer(document_output_block);
        }
        if (!workspace_kept) workspace_kept = x70_json_keepWorkspace(true);
        return;
    }
    /* A write the watchdog ended may still be read from by stock: its buffer stays until that returns.
     * That can be never, so no run is scheduled for it; the next one for any reason gives it back. */
    if (document_output && !(write_failed && FM_SettingsCard_transferPending())) {
        FM_SettingsPlatform_release(document_output_block);
        document_output_block = NULL;
        document_output = NULL;
        write_failed = false;
    }
    if (workspace_kept) workspace_kept = !x70_json_keepWorkspace(false);
}
#endif
static void finish_run(void)
{
#ifdef SETTINGS_BORROWED_MEMORY
    save_memory();
#endif
    static int read_notified;
    if(!read_notified&&x70_settings_runtime.booted&&!boot_loading()){read_notified=1;FM_SettingsRead_emit();}
#ifdef XPP_SETTINGS_SLICE
    if(!slice_armed&&slice_left()&&!FM_SettingsPlatform_slice(slice))slice_armed=1;
#endif
}
void x70_settings_run(void)
{
    if(!begin_run())return;
    x70_settings_runtime.ticks++;
#ifdef SETTINGS_BORROWED_MEMORY
    save_memory();
#endif
    run_documents(0);
    finish_run();
}
void FM_NativeSettingsContinue(void)
{
    /* Keep debounce, read backoff and new saves on the ordinary cadence.
     * The additional pass may parse or apply a returned document, so it
     * also observes the capture/menu gate before doing any owner work. */
    if(!x70_settings_runtime.running||!FM_SettingsGate_idle()||!begin_run())return;
    run_documents(1);
    finish_run();
}
static int document_pending(const struct document *doc)
{
    int i;
    if(doc->state==READING||doc->state==WRITING||doc->read_delay||
       doc->refresh_owners||output_owner==doc)return 1;
#ifdef XPP_SETTINGS_SLICE
    if(doc->state==READY&&SLICES(doc).encoding)return 1;
#endif
#ifdef XPP_SETTINGS_APPLY_STEP
    if(doc->state==READY&&doc->valid&&pending_apply(doc))return 1;
#endif
    for(i=0;i<x70_settings_runtime.count;i++){
        const struct x70_settings_file *f=x70_settings_runtime.files[i];
        if(document(f)==doc&&(f->registered==1||unsaved(f)))return 1;
    }
    return 0;
}
int x70_settings_pending(void)
{
    int i;
    if(!x70_settings_runtime.running)return 0;
    for(i=0;i<DOCUMENTS;i++)if(document_pending(&documents[i]))return 1;
#ifdef SETTINGS_BORROWED_MEMORY
    if(workspace_kept)return 1;     /* a decoder has the workspace: the next run gives it back */
#endif
    return 0;
}
unsigned int x70_settings_period(void)
{
    return x70_settings_runtime.running?(unsigned int)x70_settings_runtime.period_ms:0;
}
void x70_settings_schedule_failed(int status) { x70_settings_runtime.last_status=status; }
bool FM_NativeSettingsSavePending(void)
{
    for(int i=0;i<DOCUMENTS;i++)
        if(READ(documents[i].state)==WRITING)return true;
    for(int i=0;i<x70_settings_runtime.count;i++)
        if(unsaved(x70_settings_runtime.files[i]))return true;
    return false;
}
/* After a run while stock waits to close the SD card: 1 while a save may still end. A save that
 * does not start although no job is in the way (the heap refuses its memory) fails here: waiting would
 * only hold the camera on. The runs are 10 ms apart: another task that has the workspace or the heap
 * gets half a second to give it back, and the retries of a file that cannot be read end before that. */
#define CLOSING_RUNS 50
int x70_settings_closing(void)
{
    static int stuck;
    if(!FM_NativeSettingsSavePending()||x70_settings_inflight()||FM_SettingsCard_busy()){
        stuck=0;
        return FM_NativeSettingsSavePending();
    }
    if(++stuck<CLOSING_RUNS)return 1;
    stuck=0;
    const FM_SettingsMedium medium=FM_SettingsCard_medium();     /* a document not read yet has none */
    for(int i=0;i<x70_settings_runtime.count;i++){
        struct x70_settings_file *f=x70_settings_runtime.files[i];
        unsigned long lock=lock_tickets();
        const bool settled=unsaved(f)&&fail_pending_save(f,
            f->requested_medium==medium?FM_SETTINGS_STORAGE:FM_SETTINGS_STALE_MEDIUM);
        unlock_tickets(lock);
        if(settled)notify_saved(f);
    }
    return FM_NativeSettingsSavePending();
}
/* Boot pacing (fm_cardio.h): a document with owners that has not finished
 * its first read, or owners not applied yet. A failed read waiting for its
 * reread is done here: the reread keeps the slow cadence. */
static int boot_loading(void)
{
    int i,j;
    for(i=0;i<DOCUMENTS;i++)for(j=0;j<x70_settings_runtime.count;j++){
        struct x70_settings_file *f=x70_settings_runtime.files[j];
        if(document(f)!=&documents[i])continue;
        if(documents[i].state<READY||(documents[i].state==READY&&f->registered==1))return 1;
    }
    return 0;
}
int x70_settings_booting(void){return boot_loading();}
/* FM_BootScreenOn has begun, so runs can be scheduled. */
static bool screen_on;
static int settings_phase(void){return !x70_settings_runtime.booted&&!screen_on;}
static int start_runs(void)
{
    int status;struct x70_settings_runtime *r=&x70_settings_runtime;
    r->running=1;status=x70_settings_schedule();r->last_status=status;
    if(status<0){r->running=0;return status;}
    FM_SettingsPlatform_pace(boot_loading,x70_settings_run);return 0;
}
void x70_settings_screen_on(void)
{
    screen_on=true;
    if(x70_settings_runtime.count&&!x70_settings_runtime.running)(void)start_runs();
}
void x70_settings_boot_done(void)
{
    struct x70_settings_runtime *r=&x70_settings_runtime;
    r->booted=1;
    if(r->count&&!r->running)(void)start_runs();
}
static int valid_path(const char *path)
{
    int component=0,depth=1;
    if(!path)return 0;
    for(;*path;path++){
        if(*path=='.'){if(!component||++depth>X70_SETTINGS_SECTION_DEPTH)return 0;component=0;}
        else component++;
    }
    return component!=0;
}
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
static int validate_named(const struct x70_settings_file *f)
{
    const struct FM_NativeSettingsDocument *config=f->named_document;
    size_t length=f->filename?strlen(f->filename):0;
    if(!settings_phase())return -16;
    if(!config->decode||(!f->encode&&!f->capture)||!valid_path(f->section)||
       length<5||length>12||strcmp(f->filename+length-4,".JSN")||config->capacity<64||
       
       config->capacity%64||!config->decode_workspace||config->decode_workspace>UINT_MAX-63u)return -22;
    for(size_t j=0;j<length-4;j++)
        if((f->filename[j]<'A'||f->filename[j]>'Z')&&(f->filename[j]<'0'||f->filename[j]>'9'))return -22;
    for(int i=0;i<BUILTIN_DOCUMENTS;i++)if(!strcmp(f->filename,NAME(&documents[i])))return -17;
    if(!strcmp(f->filename,"RECIPES.JSN"))return -17;
    return 0;
}
#endif
static int register_file(struct x70_settings_file *f,int period)
{
    int i;struct x70_settings_runtime *r=&x70_settings_runtime;
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    if(f&&f->named_document){
        int status=validate_named(f);
        if(status<0)return status;
        for(i=0;i<r->count;i++)if(r->files[i]==f)return 0;
        if(named_document)return -17;
    }else
#endif
#ifdef XPP_SETTINGS_BUNDLE
    if(f&&f->filename&&!strcmp(f->filename,"RECIPES.JSN")){
        /* One owner holds the whole bundle. */
        if(!f->decode||(!f->encode&&!f->capture)||!valid_path(f->section))return -22;
        for(i=0;i<r->count;i++){if(r->files[i]==f)return 0;if(r->files[i]->document_index==2)return -17;}
    } else
#endif
    if(!f||!f->decode||(!f->encode&&!f->capture)||!valid_path(f->section)||strlen(f->section)>=128||!f->filename||(!strcmp(f->filename,"AF.JSN")?!f->document_text||strcmp(f->section,"experimental"):strcmp(f->filename,"SETTINGS.JSN")))return -22;
    if(f->capture&&(!f->capture->queued||!f->capture->writing||f->capture->queued==f->capture->writing||
       !f->capture->size||!f->capture->capture||!f->capture->encode))return -22;
    for(i=0;i<r->count;i++){
        const char *a=r->files[i]->section,*b=f->section;size_t n=strlen(a),m=strlen(b);
        if(r->files[i]==f)return 0;
        if(document(r->files[i])==document(f)&&(!strcmp(a,b)||(n<m&&!strncmp(a,b,n)&&b[n]=='.')||(m<n&&!strncmp(a,b,m)&&a[m]=='.')))return -17;
    }
    if(r->count==X70_SETTINGS_MAX_FILES)return -28;
    f->document_index=!strcmp(f->filename,"AF.JSN");
#ifdef XPP_SETTINGS_BUNDLE
    if(!strcmp(f->filename,"RECIPES.JSN"))f->document_index=2;
#endif
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    if(f->named_document){
        named_document=f->named_document;
        named_name=f->filename;
        f->document_index=BUILTIN_DOCUMENTS;
    }
#endif
    if(f->document_index==1&&!documents[1].text)documents[1].text=f->document_text;
    FM_SettingsCard_watch((unsigned int)f->document_index,f->filename);
    r->files[r->count++]=f;f->registered=1;
    if(!r->period_ms)r->period_ms=period>0?period:300;
    return 1;
}
/* FM_BootSettings owners keep their defaults until the background read.
 * The boot file loader cannot bind a snapshot to cardio. */
int x70_settings_register(struct x70_settings_file *f,int period)
{
    int status;
    if(!settings_phase())return -16;
    status=register_file(f,period);return status<0?status:0;
}
int x70_settings_start(struct x70_settings_file *f,int period)
{
    int status;
    FM_SettingsPlatform_prepare();
    status=register_file(f,period);
    if(status<0)f->io.last_error=status;
    if(status<=0)return status;
    if(settings_phase())return 0;
    if(x70_settings_runtime.running){(void)x70_settings_schedule();return 0;}
    return start_runs();
}
static unsigned int request_save(struct x70_settings_file *f,struct FM_NativeSettingsTicket *ticket,
                                 FM_SettingsMedium expected)
{
    FM_SettingsMedium medium=FM_SettingsCard_medium();
    /* Storage is closed or being compared after a sleep: the change belongs to
     * the SD card its document came from, and is written once that is back. */
    if(!medium&&document(f)->medium&&FM_SettingsCard_epoch()==document(f)->epoch)medium=document(f)->medium;
    if(expected&&medium!=expected)return 0;
    FM_CriticalToken lock=lock_tickets();
    bool settled=false;
    if(ticket&&ticket->owner){unlock_tickets(lock);return 0;}
    if(f->requested_medium!=medium&&unsaved(f)){
        f->failed=f->requested;
        settled=settle_tickets(f,f->requested_medium,f->requested,FM_SETTINGS_STALE_MEDIUM);
    }
    unsigned int generation=++f->revision;
    f->requested=generation;
    f->requested_medium=medium;
    if(medium&&f->capture)f->capture->capture(f->capture->queued);
    if(ticket){
        ticket->result=(struct FM_SettingsTicketResult){
            .state=medium?FM_SETTINGS_SAVE_PENDING:FM_SETTINGS_SAVE_FAILED,
            .failure=medium?FM_SETTINGS_SUCCESS:FM_SETTINGS_NO_MEDIUM,
            .medium=medium,.requested=generation,
        };
        ticket->owner=f;ticket->next=f->tickets;f->tickets=ticket;
    }
    if(!medium){
        f->failed=generation;
        f->save_failure=FM_SETTINGS_NO_MEDIUM;
    }
    f->io.save_request=medium!=0;
    unlock_tickets(lock);
    FM_LOG(SettingsSave_Request,f,generation,0);
    if(settled||(!medium&&ticket))notify_saved(f);
    if(!medium){
        f->io.errors++;
        f->io.last_error=f->io.status=-6;
        notify_changed(f);
        return 0;
    }
    notify_changed(f);(void)x70_settings_schedule();
    return generation;
}
void FM_NativeSettingsRequestSave(struct x70_settings_file *f,struct FM_NativeSettingsTicket *ticket)
{
    (void)request_save(f,ticket,0);
}
bool FM_NativeSettingsSaveOn(struct x70_settings_file *f,FM_SettingsMedium medium)
{
    return medium&&request_save(f,0,medium);
}
bool FM_NativeSettingsRequestSaveOn(struct x70_settings_file *f,FM_SettingsMedium medium,
                                    struct FM_NativeSettingsTicket *ticket)
{
    return medium&&request_save(f,ticket,medium);
}
struct FM_SettingsTicketResult FM_NativeSettingsAskTicket(const struct FM_NativeSettingsTicket *ticket)
{
    FM_CriticalToken lock=lock_tickets();
    struct FM_SettingsTicketResult result=ticket->result;
    unlock_tickets(lock);
    return result;
}
void FM_NativeSettingsReleaseTicket(struct FM_NativeSettingsTicket *ticket)
{
    FM_CriticalToken lock=lock_tickets();
    if(ticket->owner){
        struct FM_NativeSettingsTicket **next=&ticket->owner->tickets;
        while(*next!=ticket)next=&(*next)->next;
        *next=ticket->next;
        *ticket=(struct FM_NativeSettingsTicket){0};
    }
    unlock_tickets(lock);
}
int x70_settings_load_status(const struct x70_settings_file *f)
{
    const struct document *doc=document(f);
    if(!f->registered&&f->io.last_error<0)return f->io.last_error;
    if(f->registered!=2||doc->state<READY)return 0;
    if(NAMED(doc)&&doc->epoch!=FM_SettingsCard_epochSeen())return 0;
    if(NAMED(doc)&&doc->valid&&f->io.applied<0)return f->io.applied;
    return doc->valid?1:doc->load_error<0?doc->load_error:-5;
}
struct FM_SettingsLoadStatus FM_NativeSettingsLoadStatus(const struct x70_settings_file *f)
{
    const struct document *doc=document(f);
    struct FM_SettingsLoadStatus status={.state=FM_SETTINGS_LOAD_WAITING};
    if(f->registered!=2||doc->state<READY)return status;
    status.first_attempt_finished=true;
    if(!doc->valid){
        status.state=doc->load_error==-22?FM_SETTINGS_LOAD_INVALID:FM_SETTINGS_LOAD_STORAGE;
        status.failure=doc->load_error==-27?FM_SETTINGS_CAPACITY:
            doc->load_error==-22?FM_SETTINGS_CODEC:FM_SETTINGS_STORAGE;
        status.retries_pending=doc->read_delay!=0;
        return status;
    }
    if(f->io.applied<0){
        status.state=FM_SETTINGS_LOAD_INVALID;status.failure=FM_SETTINGS_CODEC;
        return status;
    }
    status.values_from_medium=f->io.found!=0;
    status.state=doc->salvaged?FM_SETTINGS_LOAD_SALVAGED:!doc->size?FM_SETTINGS_LOAD_DOCUMENT_MISSING:
        !f->io.found?FM_SETTINGS_LOAD_SECTION_MISSING:FM_SETTINGS_LOAD_APPLIED;
    return status;
}
int x70_settings_loaded(const struct x70_settings_file *f){return x70_settings_load_status(f)==1;}
bool FM_NativeSettingsReadStamp(const struct x70_settings_file *f,struct FM_NativeSettingsStamp *stamp)
{
    FM_SettingsMedium medium=FM_SettingsCard_medium();
    if(!medium||!x70_settings_loaded(f)||document(f)->medium!=medium)return false;
    FM_CriticalToken lock=lock_tickets();
    *stamp=(struct FM_NativeSettingsStamp){.medium=medium,.revision=f->revision};
    unlock_tickets(lock);
    return FM_SettingsCard_check(medium)==FM_SETTINGS_CARD_HELD;
}
bool FM_NativeSettingsCheckStamp(const struct x70_settings_file *f,struct FM_NativeSettingsStamp expected)
{
    struct FM_NativeSettingsStamp actual;
    return FM_NativeSettingsReadStamp(f,&actual)&&actual.medium==expected.medium&&actual.revision==expected.revision;
}
void FM_NativeSettingsVisit(void (*visit)(void *,const struct FM_NativeSettingsDiagnostic *),void *context)
{
    for(int i=0;i<x70_settings_runtime.count&&i<X70_SETTINGS_MAX_FILES;i++){
        const struct x70_settings_file *f=x70_settings_runtime.files[i];
        FM_CriticalToken lock=lock_tickets();
        const struct FM_NativeSettingsDiagnostic item={
            .document=f->filename,.path=f->section,
            .revision=f->revision,.requested=f->requested,.completed=f->completed,.failed=f->failed,
            .status=f->io.status,.error=f->io.last_error,
            .load=FM_NativeSettingsLoadStatus(f),
        };
        unlock_tickets(lock);
        visit(context,&item);
    }
}
int FM_SettingsRequestRefresh(struct x70_settings_file *const owners[],unsigned int count)
{
    if(!count||count>X70_SETTINGS_MAX_FILES||!owners||!owners[0]||!owners[0]->registered)return -22;
    struct document *doc=document(owners[0]);
    owner_mask mask=0;
    for(unsigned int i=0;i<count;i++){
        if(!owners[i]||!owners[i]->registered||document(owners[i])!=doc)return -22;
        int index=file_index(owners[i]);
        if(index<0)return -22;
        mask|=(owner_mask)1<<index;
    }
    if(doc->state!=READY||doc->refresh_owners||doc->rereading)return -16;
    if(!FM_SettingsCard_ready()||FM_SettingsCard_epoch()!=doc->epoch)return -19;
    doc->refresh_result=0;doc->refresh_owners=mask;
    (void)x70_settings_schedule();
    return 0;
}
int FM_SettingsRefreshStatus(const struct x70_settings_file *f)
{
    const struct document *doc=document(f);
    if(FM_SettingsCard_epoch()!=doc->epoch||!FM_SettingsCard_ready())return -19;
    return doc->refresh_owners?0:doc->refresh_result;
}
#ifdef XPP_SETTINGS_BUNDLE
/* The whole document's text as last read or written (its owner's encode builds on it), or 0. */
const char *x70_settings_text(const struct x70_settings_file *f,int *length)
{
    const struct document *doc=document(f);
    if(!WHOLE(doc)||!doc->valid||doc->state<READY||!doc->whole)return 0;
    *length=doc->length;return TEXT(doc);
}
#endif

