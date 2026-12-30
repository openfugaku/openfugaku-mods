/* The custom settings catalog: two folders, a small decoded cache and the
 * serialized card operations. */
#define RECIPES_IMPLEMENTATION
#include "fm_work.h"
#include "fm_features.h"
#include "fm_event.h"
#include "fm_critical_sections.h"
#include <string.h>
#include "api.h"
#include "x70mod.h"
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_sd_card_hold.h"
#include "fm_cardio_folder.h"
#include "fm_cardio_pace.h"
#include "fm_camera_state.h"
#include "fm_films.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_recipe_document.h"
#include "fm_recipe_listing.h"
#include "fm_recipe_places.h"
#include "recipes.h"
#include "native_state_target.h"
#include "recipes_target.h"

void recipes_issue(struct recipes_report *,int,int,const char *);
void recipes_menu_refresh(void);
void recipes_menu_poll(void);
extern int recipes_recall_value, recipes_recall_preview;
void recipes_recall_publish(unsigned int value){recipes_recall_value=recipes_recall_preview=(int)value;}
extern unsigned short ui_current_operation_status[];

enum { OP_BOOT=1, OP_LIST, OP_CREATE, OP_WRITE, OP_COPY, OP_MOVE, OP_RENAME,
       OP_ERASE, OP_ERASE_HIDDEN, OP_PROTECT, OP_DECODE, OP_IMPORT, OP_RELIST, OP_IMPORT_DOCUMENT, OP_FIND };
enum { START, LISTING, SETTINGS_START, SETTINGS_WAIT, NAMES_START, NAME_WAIT,
       SOURCE_WAIT, WRITE_WAIT, DELETE_WAIT, MAP_START, MAP_WAIT,
       ERASE_NEXT, IMPORT_NEXT };
/* The stock C slot IMPORT_NEXT copies next, from 0. */
static int import_slot;

X70_SHARED struct recipes_status recipes_status;
X70_SHARED struct recipes_slots recipes_slots;
X70_SHARED int recipes_auto_update;
X70_SHARED struct recipes_file recipes_files[RECIPES_FILES_MAX];
X70_SHARED struct recipes_document recipes_documents[RECIPES_CACHE_MAX];
X70_SHARED char recipes_loaded_file[13];

/* Storage callbacks publish this job to the loader through the uncached alias. */
X70_SHARED static struct FM_CardioJob job;
X70_SHARED_READ static union {
    struct FM_CardioEntry entries[RECIPES_LISTING_MAX];
    char io[8193];
} scratch;
#define entries scratch.entries
#define io scratch.io
X70_SHARED_READ static char source[RECIPES_TEXT_SIZE];
static struct recipe pending_recipe;
static struct recipes_slots pending_slots;
static char pending_name[RECIPES_NAME_MAX+1], pending_file[13];
static int operation, step, target, next, ticks, media_ready=-1;
static FM_CardioMedium medium;      /* the SD card the catalog came from */
static FM_CardioMedium sd_card(void);
static int interrupted(void);
/* The names step reads the pinned and CURRENT files first (names_first): the
 * Fn and Q screens and the menu's C rows show their names. Then the rest,
 * skipping the files read early (names_early, by catalog index). */
static int names_first;
static unsigned char names_early[(RECIPES_FILES_MAX+7)/8];
static int requested_slot, requested_place, move_slot, mirror_slot, mirror_error, copy_values, create_loads;
static int list_failed[FM_RECIPE_FOLDERS], listed_all[FM_RECIPE_FOLDERS];
static struct FM_RecipeListing listing = {&job, entries, RECIPES_LISTING_MAX, "*.*", 0, false};
static int slots_loaded, map_retries, retry_wait, retry_pending, quiet_retry;
static int map_known;                          /* slots_loaded, and the SD card's slots are really in */
/* C slots whose file no folder lists: bit n for C(n+1). Set by OP_FIND only. */
static unsigned char slots_absent;
static int find_slot, find_folder, read_tries;
/* 1 while this SD card's first catalog read is still finding the map: the
 * settings library may load the document, but nothing is saved for an SD card
 * whose map our own read has not confirmed. */
static int slots_booting;
static int power_on_read, power_on_checked;
static struct recipes_slots saved_map;
static int map_dirty, mapping_request;
static X70_SHARED struct FM_NativeSettingsTicket dirty_ticket, active_ticket, mapping_ticket;
static unsigned int write_bytes;
static int hidden_changed, erase_next, marks_waiting;
/* A complete scan of both folders proves a new filename is free. */
static int catalog_complete, save_refused;
/* 1 from a card change until our own read has the new card's map: a document
 * finishing its earlier load in that window describes the card that left. */
static int card_changed;
/* A failed folder listing leaves the catalog unknown, which refuses every
 * save: list both folders again, backing off to ~10 s. */
static int list_retry, list_retries, list_wait;

static int folder_of(int index)
{ return index >= 0 && index < recipes_status.count ? recipes_files[index].folder : 0; }

/* ---- Pin map and CURRENT ---------------------------------------------- */
struct slots_snapshot { struct recipes_slots slots; int known; };
static X70_SHARED struct slots_snapshot queued_slots,writing_slots;
/* The cached table is display metadata, never a decoded recipe. Registration
 * at BootSettings reads it from SD boot's settings copy before REC. */
X70_SHARED static settings_recipes_t boot_names;
X70_SHARED static volatile int names_cached, labels_booting;
static int labels_dirty;
extern struct x70_settings_file recipes_settings;
static const char *cached_name(const char *file)
{
    unsigned int i;
    if(!names_cached||!file||!file[0])return 0;
    for(i=0;i<boot_names.names.n;++i)
        if(FM_RecipeName_equal(file,boot_names.names.items[i].file)&&boot_names.names.items[i].name[0])return boot_names.names.items[i].name;
    return 0;
}
static void collect_name(settings_recipes_names_t *names,const char *file)
{
    unsigned int i;int index;const char *name=0;
    if(!file[0])return;
    for(i=0;i<names->n;++i)if(FM_RecipeName_equal(names->items[i].file,file))return;
    index=recipes_find_file(file);
    if(index>=0&&recipes_files[index].name[0])name=recipes_files[index].name;
    else if(index>=0||!listed_all[0]||!listed_all[1])name=cached_name(file);
    if(!name||!name[0]||names->n==8)return;
    strcpy(names->items[names->n].file,file);strcpy(names->items[names->n].name,name);++names->n;
}
static void collect_names(settings_recipes_names_t *names,const struct recipes_slots *slots)
{
    int i;memset(names,0,sizeof *names);
    for(i=0;i<7;++i)collect_name(names,slots->file[i]);
    collect_name(names,slots->current);
}
static void verify_names(void)
{
    static settings_recipes_names_t verified;
    unsigned int i,j;
    collect_names(&verified,&recipes_slots);
    if(verified.n!=boot_names.names.n)labels_dirty=1;
    for(i=0;i<verified.n;++i){
        for(j=0;j<boot_names.names.n;++j)
            if(FM_RecipeName_equal(verified.items[i].file,boot_names.names.items[j].file)&&
               !strcmp(verified.items[i].name,boot_names.names.items[j].name))break;
        if(j==boot_names.names.n)labels_dirty=1;
    }
    names_cached=0;__sync_synchronize();
    boot_names.names=verified;
    __sync_synchronize();names_cached=1;
    /* All pinned/CURRENT reads have finished. No cache write competes with
     * them; an unchanged table leaves SETTINGS.JSN untouched. */
    if(labels_dirty&&slots_loaded&&catalog_complete&&!list_failed[0]&&!list_failed[1]&&!mapping_request){
        FM_NativeSettingsReleaseTicket(&active_ticket);
        FM_NativeSettingsRequestSave(&recipes_settings,&active_ticket);labels_dirty=0;
    }
}
static char *boot_slot_file(int slot){return FM_RecipePlaces_slot(&boot_names,slot);}
static int slots_decode(const char *text,int length)
{
    struct recipes_slots candidate;int i,j;
    names_cached=0;
    if(FM_RecipePlaces_decode(text,length,&boot_names)<0)return -22;
    memset(&candidate,0,sizeof candidate);
    for(i=0;i<7;++i)strcpy(candidate.file[i],boot_slot_file(i+1));
    /* One file is in at most one slot: the first slot wins. */
    for(i=0;i<7;++i)if(candidate.file[i][0])
        for(j=i+1;j<7;++j)if(candidate.file[j][0]&&FM_RecipeName_equal(candidate.file[i],candidate.file[j]))candidate.file[j][0]=0;
    candidate.active=boot_names.active>=1&&boot_names.active<=7?boot_names.active:0;
    candidate.auto_update=boot_names.auto_update;candidate.stock_imported=boot_names.stock_imported;
    strcpy(candidate.current,boot_names.current);
    for(i=0;i<7;++i)strcpy(boot_slot_file(i+1),candidate.file[i]);
    /* Ignore optional cache rows that are not valid recipe filenames. */
    for(i=0;i<(int)boot_names.names.n;++i)if(!FM_RecipeFile_valid(boot_names.names.items[i].file))boot_names.names.items[i].name[0]=0;
    recipes_slots=saved_map=candidate;recipes_auto_update=candidate.auto_update;
    __sync_synchronize();names_cached=1;
    recipes_status.generation++;return 1;
}
static void capture_slots(void *out)
{
    struct slots_snapshot *snapshot=out;
    snapshot->slots=mapping_request?pending_slots:recipes_slots;
    snapshot->known=mapping_request||slots_loaded;
}
static int slots_encode(const void *input,struct x70_json_writer *writer)
{
    const struct slots_snapshot *snapshot=input;
    settings_recipes_t value;const struct recipes_slots *slots=&snapshot->slots;
    /* The map for the card in the slot is not known yet (a card was inserted
     * or removed while on). Fail this save so the library keeps the card's
     * previous section text instead of writing another card's map. */
    if(!snapshot->known)return -22;
    memset(&value,0,sizeof value);
    for(int slot=1;slot<=7;++slot)strcpy(FM_RecipePlaces_slot(&value,slot),slots->file[slot-1]);
    value.active=slots->active;value.auto_update=slots->auto_update;
    strcpy(value.current,slots->current);value.stock_imported=slots->stock_imported!=0;
    collect_names(&value.names,slots);
    return json_emit_settings_recipes(&value,0,writer);
}
static const struct FM_NativeSettingsCapture slots_capture={
    &queued_slots,&writing_slots,sizeof queued_slots,capture_slots,slots_encode,
};
/* A document that finished loading after a card change describes the earlier
 * card: it must not release the next card's saves. */
static void slots_applied(int result){if(result>=0&&!card_changed){slots_loaded=map_known=1;slots_booting=0;}}
X70_SHARED struct x70_settings_file recipes_settings=
    X70_SETTINGS_SECTION("recipes",slots_decode,0,0,0,slots_applied,.capture=&slots_capture);
static int slots_ready(void){return slots_loaded||slots_booting;}
static void register_names(void){labels_booting=1;(void)x70_settings_register(&recipes_settings,300);}
FM_ON(FM_BootSettings,register_names);


/* ---- Catalog and decoded cache --------------------------------------- */
int recipes_catalog_count(void){return recipes_status.count;}
const struct recipes_file *recipes_catalog_file(int index)
{ return index>=0&&index<recipes_status.count?&recipes_files[index]:0; }
int recipes_find_file(const char *file)
{
    int i;if(!file||!file[0])return -1;
    for(i=0;i<recipes_status.count;++i)if(FM_RecipeName_equal(file,recipes_files[i].file))return i;
    return -1;
}
static int cache_find(int index)
{
    int i;for(i=0;i<RECIPES_CACHE_MAX;++i)if(recipes_documents[i].valid&&recipes_documents[i].index==index)return i;return -1;
}
const struct recipe *recipes_recipe(int index)
{
    int i;if(index<0||index>=recipes_status.count)return 0;
    for(i=0;i<RECIPES_CACHE_MAX;++i)if(recipes_documents[i].valid&&recipes_documents[i].index==index)return &recipes_documents[i].recipe;
    return 0;
}
const struct recipe *recipes_catalog_recipe(int index){return recipes_recipe(index);}
/* Tests call it by symbol. */
X70_TOOL_ENTRY(recipes_catalog_recipe);
static void cache_clear(void)
{
    int i;memset(recipes_documents,0,sizeof recipes_documents);
    for(i=0;i<RECIPES_CACHE_MAX;++i)recipes_documents[i].index=-1;
}
static int cache_role(int index)
{
    int slot=recipes_slot(index);
    if(slot)return slot-1;
    if(recipes_status.current==index)return 7;
    return RECIPES_CACHE_MAX-1;
}
static void cache_put(int role,int index,const struct recipe *r)
{
    if(role<0||role>=RECIPES_CACHE_MAX)role=RECIPES_CACHE_MAX-1;
    recipes_documents[role].recipe=*r;recipes_documents[role].index=(short)index;recipes_documents[role].valid=1;
    if(index>=0&&index<recipes_status.count)recipes_files[index].unreadable=recipes_files[index].unread=0;
}
static void cache_pin_roles(void)
{
    int next[RECIPES_CACHE_MAX],i,have=0;
    /* A request decodes into the working entry. If it just became CURRENT,
     * move it to CURRENT's role instead of clearing it below. The loop
     * below only rewrites index and valid, so the body stays in place
     * (no recipe-sized copy on the timer task's stack). */
    i=RECIPES_CACHE_MAX-1;
    if(recipes_status.current>=0&&recipes_documents[i].valid&&recipes_documents[i].index==recipes_status.current)have=1;
    for(i=0;i<RECIPES_CACHE_MAX;++i)next[i]=-1;
    for(i=1;i<=7;++i){int index=recipes_slot_file(i);if(index>=0)next[i-1]=index;}
    if(recipes_status.current>=0&&recipes_status.current<recipes_status.count)next[7]=recipes_status.current;
    /* A slot's file can change between pins (a COPY into a favorite remaps
     * it); its decoded body belongs to the old index. */
    for(i=0;i<RECIPES_CACHE_MAX;++i){
        if(next[i]<0||recipes_documents[i].index!=next[i])recipes_documents[i].valid=0;
        recipes_documents[i].index=(short)next[i];
    }
    if(have){recipes_documents[7].recipe=recipes_documents[RECIPES_CACHE_MAX-1].recipe;recipes_documents[7].valid=1;}
}
static void cache_remove(int index)
{
    int i;for(i=0;i<RECIPES_CACHE_MAX;++i){
        if(recipes_documents[i].index==index)recipes_documents[i].valid=0;
        if(recipes_documents[i].index>index)--recipes_documents[i].index;
    }
}
void recipes_cache_current(int index)
{
    recipes_status.current=index>=0&&index<recipes_status.count?index:-1;
    if(recipes_status.current>=0)strcpy(recipes_slots.current,recipes_files[index].file);else recipes_slots.current[0]=0;
    if(recipes_status.current>=0)strcpy(recipes_loaded_file,recipes_files[index].file);else recipes_loaded_file[0]=0;
    cache_pin_roles();
}
enum recipes_slot_state recipes_slot_state(int slot)
{
    int index,card=sd_card()!=0;
    if(slot<1||slot>7)return RECIPES_SLOT_EMPTY;
    /* A repeated listing empties the catalog without being busy. One file's
     * read leaves the other files' recipes in place. */
    if(((recipes_status.busy||READ(operation))&&!recipes_reading())||card!=media_ready)return RECIPES_SLOT_WAITS;
    if(!card)return RECIPES_SLOT_NO_CARD;
    if(!slots_loaded||!map_known)return RECIPES_SLOT_WAITS;
    if(!recipes_slots.file[slot-1][0])return RECIPES_SLOT_EMPTY;
    index=recipes_slot_file(slot);
    if(index>=0&&recipes_recipe(index))return RECIPES_SLOT_RECIPE;
    if(recipes_status.busy)return RECIPES_SLOT_WAITS;
    if(index<0)return slots_absent>>(slot-1)&1?RECIPES_SLOT_UNREADABLE:RECIPES_SLOT_UNREAD;
    return recipes_files[index].unreadable?RECIPES_SLOT_UNREADABLE:RECIPES_SLOT_UNREAD;
}

const struct recipe *recipes_pinned_recipe(int slot)
{ int index=recipes_slot_file(slot);return index>=0?recipes_recipe(index):0; }
const struct recipe *recipes_loaded_recipe(void)
{ return recipes_recipe(recipes_find_file(recipes_loaded_file)); }
int recipes_is_loaded(int index)
{ return index>=0&&index<recipes_status.count&&FM_RecipeName_equal(recipes_loaded_file,recipes_files[index].file); }
int recipes_first_pin(int index){return recipes_slot(index);}
const char *FM_Recipes_favoriteName(int slot)
{
    const char *file;int index;
    if(slot<1||slot>7)return 0;
    file=recipes_slots.file[slot-1];
    if(!file[0]&&labels_booting&&names_cached)file=boot_slot_file(slot);
    index=recipes_find_file(file);
    if(index>=0&&recipes_files[index].name[0])return recipes_files[index].name;
    return labels_booting||index>=0?cached_name(file):0;
}
int FM_Recipes_bootSelection(void)
{
    int i;
    if(!labels_booting||!names_cached||!boot_names.current[0])return -1;
    for(i=1;i<=7;++i)
        if(FM_RecipeName_equal(boot_names.current,boot_slot_file(i))&&FM_Recipes_favoriteName(i))return i-1;
    return 7;
}
const char *recipes_active_name(void)
{
    const struct recipe *recipe=recipes_status.active?recipes_pinned_recipe(recipes_status.active):0;
    if(recipe&&recipe->name[0])return recipe->name;
    if(labels_booting&&names_cached){
        int index=recipes_find_file(boot_names.current);
        if(index>=0&&recipes_files[index].name[0])return recipes_files[index].name;
        return cached_name(boot_names.current);
    }
    return 0;
}

/* ---- Settings and boot state ----------------------------------------- */
static void save_map(struct FM_NativeSettingsTicket *ticket)
{
    FM_NativeSettingsReleaseTicket(ticket);
    FM_NativeSettingsRequestSave(&recipes_settings,ticket);
}
static void set_active(int number)
{
    if(recipes_slots.active==number&&FM_NativeSettingsAskTicket(&active_ticket).state!=FM_SETTINGS_SAVE_FAILED)return;
    recipes_slots.active=number;
    if(!mapping_request)save_map(&active_ticket);
}
/* The X30 stock-choice restore queues no shared SETTINGS write on a load, so
 * request one again after the loaded pin becomes the active recipe. */
void recipes_save_active(void)
{
    if(!mapping_request)save_map(&active_ticket);
}
void recipes_select_stock_number(int number){set_active(number);}
void recipes_select_base(void){set_active(0);}
void recipes_accept_file(int index,int slot)
{
    const struct recipe *r=recipes_recipe(index);
    if(index<0||index>=recipes_status.count)return;
    recipes_status.current=index;strcpy(recipes_slots.current,recipes_files[index].file);
    strcpy(recipes_loaded_file,recipes_files[index].file);
    recipes_status.active=slot;recipes_slots.active=slot;
    recipes_status.result=0; /* not an earlier operation's failure */
    cache_pin_roles();
    if(r){recipes_status.ev_present=FM_BITS_TEST(r->present,RECIPE_EV);recipes_status.ev_thirds=r->values[RECIPE_EV];}
    recipes_recall_publish(slot?slot-1:7);
    if(!mapping_request)save_map(&active_ticket);
    recipes_status.generation++;recipes_menu_refresh();
}
/* The camera's own Cn was applied, so no file is CURRENT. The stored number
 * without a CURRENT says the same after the next power on. */
void recipes_accept_stock(int slot,int result)
{
    recipes_cache_current(-1);
    recipes_status.active=recipes_slots.active=slot;
    recipes_status.ev_present=recipes_status.ev_thirds=0;
    recipes_status.result=result;
    recipes_recall_publish(slot-1);
    if(slots_loaded&&!mapping_request)save_map(&active_ticket);
    recipes_status.generation++;recipes_menu_refresh();
}
static void resume_current(void)
{
    int index=-1;
    if(recipes_slots.current[0])index=recipes_find_file(recipes_slots.current);
    /* The camera's own Cn was in use and Cn's file can be read again: the live
     * settings are not that recipe's, so Cn stays free to be chosen. */
    else if(recipes_pinned_recipe(recipes_slots.active))recipes_slots.active=0;
    if(index>=0){
        const struct recipe *r;
        recipes_status.current=index;strcpy(recipes_loaded_file,recipes_files[index].file);
        recipes_status.active=recipes_slot(index);if(recipes_status.active)recipes_slots.active=recipes_status.active;
        r=recipes_recipe(index);if(r){recipes_status.ev_present=FM_BITS_TEST(r->present,RECIPE_EV);recipes_status.ev_thirds=r->values[RECIPE_EV];}
    }else{recipes_status.current=-1;recipes_loaded_file[0]=0;recipes_status.active=recipes_slots.active;}
    recipes_recall_publish(recipes_status.active?recipes_status.active-1:7);
}
static void forget_current(void)
{
    recipes_status.current=-1;recipes_loaded_file[0]=0;recipes_status.active=0;
    /* The card in the slot was inserted while on: its stored CURRENT and
     * number belong to another session. Drop them in RAM and leave its
     * SETTINGS.JSN alone; the next power on resumes from the file. */
    recipes_slots.current[0]=0;recipes_slots.active=0;recipes_recall_publish(7);
}

/* A confirmed move can arrive while its setting page is reading the same file.
 * Keep that read in flight and continue directly into the favorite write. */
static int favorite_after_decode;
static int move_recipe(const struct recipe *r);

/* From the request of an operation that changes the SD card until its result (fm_sd_card_hold.h). */
static struct FM_SdCardTicket save_ticket;
static int changes_sd_card(int which)
{
    return which!=OP_BOOT&&which!=OP_LIST&&which!=OP_RELIST&&which!=OP_DECODE&&which!=OP_FIND;
}
static void finish(int result)
{
    unsigned int state = FM_Critical_localEnter();
    int slot = favorite_after_decode;
    favorite_after_decode = 0;
    if (operation == OP_DECODE && slot && result >= 0) {
        (void)FM_SdCardTicket_open(&save_ticket);
        operation = OP_MOVE;
        requested_place = RECIPES_FAVORITE;
        move_slot = slot;
        FM_Critical_localLeave(state);
        result = move_recipe(&pending_recipe);
        if (result >= 0) { step = MAP_START; return; }
        state = FM_Critical_localEnter();
    }
    if(save_refused){save_refused=0;if(result>=0)result=-4;}
    /* Its read is over: work that only waits for this file leaves it alone. */
    if(operation==OP_DECODE&&result<0&&target>=0&&target<recipes_status.count&&!recipes_files[target].unreadable)
        recipes_files[target].unread=1;
    recipes_status.result=result;recipes_status.generation++;recipes_status.ready=1;recipes_status.busy=0;
    if((operation==OP_BOOT||operation==OP_IMPORT)&&result>=0)labels_booting=0;
    operation=0;FM_Critical_localLeave(state);FM_SdCardTicket_close(&save_ticket);recipes_menu_refresh();
}
static void retry(int result)
{
    retry_pending=1;quiet_retry=0;if(map_retries<5)++map_retries;retry_wait=1<<map_retries;finish(result);
}
static int reserve_index(int index)
{
    if(recipes_status.busy||operation)return -1;
    if(!recipes_status.ready||!FM_Cardio_ready())return -3;
    if(index>=0&&(index>=recipes_status.count||!recipes_files[index].file[0]))return -4;
    memset(&recipes_status.report,0,sizeof recipes_status.report);
    recipes_status.result=0;recipes_status.busy=1;step=START;ticks=0;target=index;copy_values=0;create_loads=0;
    if(index>=0){strcpy(pending_file,recipes_files[index].file);strcpy(pending_name,recipes_files[index].name);}
    pending_slots=recipes_slots;hidden_changed=0;marks_waiting=0;mirror_slot=0;mirror_error=0;
    return 0;
}

/* A worker may run as soon as it is scheduled. Publish its arguments first. */
static int queue_operation(int next_operation)
{
    if(changes_sd_card(next_operation)&&!FM_SdCardTicket_open(&save_ticket)){
        recipes_status.busy=0;return -4;    /* the SD card is being closed */
    }
    __sync_synchronize();
    operation=next_operation;
    recipes_wake();
    return 0;
}

/* ---- Filename and folder helpers ------------------------------------- */
static int choose_filename(void)
{
    int serial,i;
    for(serial=0;serial<256;++serial){
        recipes_filename(pending_name,serial,pending_file);
        for(i=0;i<recipes_status.count;++i)if(FM_RecipeName_equal(recipes_files[i].file,pending_file))break;
        if(i<recipes_status.count)continue;
        for(i=0;i<7;++i)if(FM_RecipeName_equal(recipes_slots.file[i],pending_file))break;
        if(i==7&&!recipes_marks_named(pending_file))return 0;
    }
    return -5;
}
static void collect_folder(int folder)
{
    int i,n=recipes_status.count;
    recipes_status.count=n;
    for(i=0;i<job.count;++i){
        const struct FM_CardioEntry *entry=FM_RecipeListing_file(&listing,i);
        if(!entry||recipes_find_file(entry->name)>=0)continue;
        if(n==RECIPES_FILES_MAX){listed_all[folder]=0;continue;}
        strcpy(recipes_files[n].file,entry->name);recipes_files[n].name[0]=0;
        recipes_files[n].film=-1;recipes_files[n].folder=(unsigned char)folder;recipes_files[n].protected=0;recipes_files[n].author=0;recipes_files[n].original=0;recipes_files[n].unreadable=recipes_files[n].unread=0;++n;recipes_status.count=n;
    }
    recipes_status.count=n;
    listed_all[folder]=FM_RecipeListing_whole(&listing)&&n<RECIPES_FILES_MAX;
    recipes_status.seen+=job.seen;
}
static void publish_metadata(int index,int length)
{
    struct FM_RecipeSummary summary;
    recipes_files[index].author=0; /* before the lookup, so this file's old author can be replaced */
    recipes_files[index].unreadable=recipes_files[index].unread=0;
    if(recipes_summary(io,length,&summary)==0){
        strcpy(recipes_files[index].name,summary.name);
        recipes_files[index].author=(unsigned char)recipes_author_id(summary.author);
        recipes_files[index].film=(short)(summary.film[0]?FM_Films_lookup(summary.film):-1);
        recipes_files[index].protected=summary.protected;
        recipes_files[index].original=summary.original;
    }else{recipes_files[index].name[0]=0;recipes_files[index].film=-1;recipes_files[index].protected=0;recipes_files[index].original=0;}
    if(recipes_slot(index)||recipes_status.current==index){
        ++recipes_status.generation;recipes_menu_refresh();
    }
}
static void publish_recipe(int index,const struct recipe *r)
{
    strcpy(recipes_files[index].name,r->name);recipes_files[index].film=(short)recipes_film_code(r);
    recipes_files[index].protected=(unsigned char)!!r->protected;
    cache_put(cache_role(index),index,r);
}
/* Moves next to the next file the names step reads; count once all are read. */
static int name_early(int index){return names_early[index>>3]&(1<<(index&7));}
static void names_seek(void)
{
    for(;;){
        if(names_first)while(next<recipes_status.count&&cache_role(next)>=RECIPES_CACHE_MAX-1)++next;
        else while(next<recipes_status.count&&name_early(next))++next;
        if(next<recipes_status.count||!names_first)return;
        names_first=0;next=0;verify_names();
    }
}
static void read_source(int index)
{
    source[0]=0;
    if(recipes_files[index].file[0]==0||recipes_files[index].folder>1){finish(-22);return;}
    if(!FM_Cardio_read(&job,FM_RecipeFolder_path(recipes_files[index].folder),recipes_files[index].file,source,RECIPES_TEXT_SIZE))step=SOURCE_WAIT;
}
/* One file's read failed without an answer about the file. The SD card can be
 * busy or just inserted: read it again on the next runs, three times in all. */
static void read_again(void)
{
    if(++read_tries<3)step=START;else finish(-4);
}
/* 1: the SD card answered (`source` is the file). 0: it has no such file. -1: it did not answer. */
static int source_answer(void)
{
    if(job.state==FM_CARDIO_DONE)return 1;
    return job.status==FM_CARDIO_MISSING&&!job.handle?0:-1;
}
/* A C slot's file that no listing had: it was put back, or a listing failed. */
static void find_step(void)
{
    const char *file=recipes_slots.file[find_slot-1];
    int index=recipes_status.count,rc;
    if(step==START){
        source[0]=0;
        if(!FM_Cardio_read(&job,FM_RecipeFolder_path(find_folder),file,source,RECIPES_TEXT_SIZE))step=SOURCE_WAIT;
        return;
    }
    if(interrupted()){step=START;return;}
    rc=source_answer();
    if(rc<0){read_again();return;}
    if(!rc&&!find_folder){find_folder=1;read_tries=0;step=START;return;}
    /* A full catalog has no room to use the file either. */
    if(!rc||index==RECIPES_FILES_MAX){slots_absent|=(unsigned char)(1<<(find_slot-1));finish(0);return;}
    source[job.length]=0;
    rc=recipes_parse(&pending_recipe,source,job.length,0);
    if(rc==-16){read_again();return;}
    memset(&recipes_files[index],0,sizeof recipes_files[index]);
    strcpy(recipes_files[index].file,file);recipes_files[index].folder=(unsigned char)find_folder;
    __sync_synchronize();
    recipes_status.count=index+1;
    memcpy(io,source,(unsigned int)job.length+1);publish_metadata(index,job.length);
    if(rc>=0)cache_put(cache_role(index),index,&pending_recipe);else recipes_files[index].unreadable=1;
    recipes_marks_refresh(1);finish(0);
}
static int padded(int length,unsigned int previous)
{
    unsigned int count;
    if(length<0||length>=RECIPES_TEXT_SIZE||previous>=RECIPES_TEXT_SIZE)return -5;
    count=(unsigned int)length>previous?(unsigned int)length:previous;
    memset(io+length,'\n',count-length);io[count]=0;return (int)count;
}
/* One write in place: a new file is created, an existing one is
 * overwritten from its start and never shortened (padded). */
static const char *write_folder,*write_file;
static int write_previous;              /* bytes of `source` the file holds now; 0: a new file */
static void start_replace(const char *folder,const char *file,int previous_length)
{
    if(!catalog_complete){finish(-4);return;}
    write_folder=folder;write_file=file;write_previous=previous_length;
    if(FM_Cardio_replace(&job,medium,folder,file,io,(int)write_bytes,source,previous_length)){finish(-4);return;}
    step=WRITE_WAIT;
}
static void start_write(const char *folder,const char *file){start_replace(folder,file,0);}

/* ---- Card operations ------------------------------------------------- */
int recipes_create(const char *name,const struct recipe *source,int slot)
{
    char checked[RECIPES_NAME_MAX+1];int rc;
    if(!name||!FM_RecipeName_copy(checked,name,RECIPES_NAME_MAX+1)||slot<0||slot>7)return -2;
    rc=reserve_index(-1);if(rc)return rc;
    if(recipes_status.count==RECIPES_FILES_MAX){recipes_status.busy=0;return -5;}
    create_loads=!source;requested_slot=slot;
    if(source)pending_recipe=*source;
    else if(recipes_capture(&pending_recipe,checked,&recipes_status.report)<0){recipes_status.busy=0;return -2;}
    strcpy(pending_recipe.name,checked);pending_recipe.protected=0;strcpy(pending_name,checked);pending_file[0]=0;
    return queue_operation(OP_CREATE);
}
int recipes_create_from(const char *name,const struct recipe *source){return recipes_create(name,source,0);}
int FM_Recipes_importDocument(const char *text, int length)
{
    if (!text || length <= 0 || length >= RECIPES_TEXT_SIZE)
        return -22;

    struct recipe recipe;
    int result = recipes_parse(&recipe, text, length, 0);
    if (result < 0)
        return result;

    char name[RECIPES_NAME_MAX + 1];
    if (!FM_RecipeName_copy(name,recipe.name,RECIPES_NAME_MAX+1))
        return -22;

    result = reserve_index(-1);
    if (result)
        return result;
    if (recipes_status.count >= RECIPES_FILES_MAX) {
        recipes_status.busy = 0;
        return -5;
    }

    strcpy(pending_name, name);
    memcpy(io, text, (size_t)length);
    io[length] = 0;
    write_bytes = (unsigned int)length;
    return queue_operation(OP_IMPORT_DOCUMENT);
}

int recipes_write(int index,const struct recipe *values)
{
    int rc;if(index<0||!values)return -2;rc=reserve_index(index);if(rc)return rc;
    /* Whatever it holds, it is not a recipe of ours to overwrite. */
    if(recipes_files[index].unreadable){recipes_status.busy=0;return -4;}
    if(recipes_files[index].protected){recipes_status.busy=0;return -13;}
    pending_recipe=*values;if(recipes_files[index].name[0])strcpy(pending_recipe.name,recipes_files[index].name);
    pending_recipe.protected=recipes_files[index].protected;return queue_operation(OP_WRITE);
}
int recipes_update_file(int index)
{
    int rc;if(index<0)return -2;rc=reserve_index(index);if(rc)return rc;
    if(recipes_files[index].unreadable){recipes_status.busy=0;return -4;}
    if(recipes_files[index].protected){recipes_status.busy=0;return -13;}
    if(recipes_capture(&pending_recipe,recipes_files[index].name,&recipes_status.report)<0){recipes_status.busy=0;return -2;}
    pending_recipe.protected=recipes_files[index].protected;return queue_operation(OP_WRITE);
}
int recipes_update_snapshot(int index,const struct recipe *snapshot)
{ return snapshot?recipes_write(index,snapshot):-2; }
int recipes_copy_to(int index,const struct recipe *values,int slot)
{
    int rc;if(index<0||slot<0||slot>7)return -2;rc=reserve_index(index);if(rc)return rc;
    requested_slot=slot;copy_values=values!=0;
    if(values)pending_recipe=*values;return queue_operation(OP_COPY);
}
int recipes_move_to(int index,int place,int slot)
{
    int rc;if(index<0||place<RECIPES_LIBRARY||place>RECIPES_HIDDEN)return -2;
    if(place==RECIPES_FAVORITE&&(slot<1||slot>7))return -2;
    unsigned int state = FM_Critical_localEnter();
    if (place == RECIPES_FAVORITE && operation == OP_DECODE && target == index) {
        int accepted = !favorite_after_decode || favorite_after_decode == slot;
        if (accepted) favorite_after_decode = slot;
        FM_Critical_localLeave(state);
        return accepted ? 0 : -1;
    }
    FM_Critical_localLeave(state);
    rc=reserve_index(index);if(rc)return rc;requested_place=place;move_slot=slot;return queue_operation(OP_MOVE);
}
int recipes_pin(int index,int slot){return recipes_move_to(index,RECIPES_FAVORITE,slot);}
int recipes_unpin(int index){return recipes_move_to(index,RECIPES_LIBRARY,0);}
int recipes_rename(int index,const char *name)
{
    char checked[RECIPES_NAME_MAX+1];int rc;
    if(!name||!FM_RecipeName_copy(checked,name,RECIPES_NAME_MAX+1)||index<0)return -2;
    rc=reserve_index(index);if(rc)return rc;
    if(recipes_files[index].protected){recipes_status.busy=0;return -13;}
    strcpy(pending_name,checked);return queue_operation(OP_RENAME);
}
int recipes_erase(int index)
{
    int rc;if(index<0)return -2;rc=reserve_index(index);if(rc)return rc;
    if(recipes_files[index].protected){recipes_status.busy=0;return -13;}
    return queue_operation(OP_ERASE);
}
int recipes_delete(int index){return recipes_erase(index);}
int recipes_erase_hidden(void)
{
    int rc=reserve_index(-1);if(rc)return rc;erase_next=0;return queue_operation(OP_ERASE_HIDDEN);
}
int recipes_set_protected(int index,int on)
{
    int rc;if(index<0)return -2;rc=reserve_index(index);if(rc)return rc;
    requested_slot=!!on;return queue_operation(OP_PROTECT);
}
int recipes_list_files(void)
{
    if(recipes_status.busy||operation)return -1;
    if(!FM_Cardio_ready())return -3;
    step=START;recipes_status.busy=1;return queue_operation(OP_BOOT);
}
int recipes_request(int index)
{
    int rc;if(recipes_recipe(index))return 0;rc=reserve_index(index);if(rc)return rc;
    recipes_files[index].unreadable=recipes_files[index].unread=0;read_tries=0;
    return queue_operation(OP_DECODE);
}
int recipes_load(int index)
{
    const struct recipes_file *file=recipes_catalog_file(index);
    if(file&&!recipes_recipe(index)&&(file->unreadable||file->unread))return -4;
    return recipes_request(index);
}
int recipes_reading(void){int now=READ(operation);return now==OP_DECODE||now==OP_FIND;}
int recipes_request_slot(int slot)
{
    int rc,index;
    if(slot<1||slot>7||!recipes_slots.file[slot-1][0])return -4;
    index=recipes_slot_file(slot);
    if(index>=0)return READ(operation)==OP_DECODE&&target==index?0:recipes_request(index);
    if(READ(operation)==OP_FIND&&find_slot==slot)return 0;
    rc=reserve_index(-1);if(rc)return rc;
    slots_absent&=(unsigned char)~(1<<(slot-1));find_slot=slot;find_folder=read_tries=0;
    return queue_operation(OP_FIND);
}
int recipes_slots_retry(void)
{
    if(!slots_loaded||map_known)return 0;
    (void)recipes_list_files();
    return 1;
}

static void remove_catalog(int index)
{
    int i;char file[13];
    if(index<0||index>=recipes_status.count)return;
    strcpy(file,recipes_files[index].file);
    if(recipes_status.current==index){recipes_status.current=-1;recipes_loaded_file[0]=0;recipes_status.active=0;pending_slots.active=0;pending_slots.current[0]=0;recipes_recall_publish(7);}
    else if(recipes_status.current>index)--recipes_status.current;
    for(i=index;i+1<recipes_status.count;++i)recipes_files[i]=recipes_files[i+1];
    --recipes_status.count;cache_remove(index);
    for(i=0;i<7;++i)if(FM_RecipeName_equal(pending_slots.file[i],file))pending_slots.file[i][0]=0;
    if(recipes_marks_forget(file))hidden_changed=1;
    recipes_marks_refresh(1);
}

static int move_recipe(const struct recipe *r)
{
    int i,slot=move_slot;
    pending_slots=recipes_slots;
    if(requested_place==RECIPES_FAVORITE){
        if(slot<1||slot>7)return -2;
        for(i=0;i<7;++i)if(FM_RecipeName_equal(pending_slots.file[i],recipes_files[target].file))pending_slots.file[i][0]=0;
        strcpy(pending_slots.file[slot-1],recipes_files[target].file);
        if(recipes_status.current==target)pending_slots.active=slot;
        else if(pending_slots.active==slot)pending_slots.active=0;
        if(r!=&pending_recipe)pending_recipe=*r;
        mirror_slot=slot;
    }else if(requested_place==RECIPES_HIDDEN){
        for(i=0;i<7;++i)if(FM_RecipeName_equal(pending_slots.file[i],recipes_files[target].file)){pending_slots.file[i][0]=0;if(pending_slots.active==i+1)pending_slots.active=0;}
        if(recipes_hidden_set(target,1))hidden_changed=1;
    }else{
        for(i=0;i<7;++i)if(FM_RecipeName_equal(pending_slots.file[i],recipes_files[target].file)){pending_slots.file[i][0]=0;if(pending_slots.active==i+1)pending_slots.active=0;}
        if(recipes_hidden_set(target,0))hidden_changed=1;
    }
    return 0;
}

/* ---- Timer state machine --------------------------------------------- */
static int rec_idle(void)
{
    unsigned int status=*(volatile unsigned short *)&ui_current_operation_status[FUJIMOD_NATIVE_CREC_INDEX];
    return *(const volatile int *)FUJIMOD_NATIVE_MODE_ADDRESS==(int)FUJIMOD_NATIVE_REC_MODE&&FUJIMOD_NATIVE_REC_IDLE(status);
}
static void boot_list(void)
{
    slots_absent=0;FM_RecipeListing_restart(&listing);list_failed[0]=list_failed[1]=0;listed_all[0]=listed_all[1]=0;recipes_status.count=0;recipes_status.seen=0;
    catalog_complete=0;step=LISTING;
}
static void advance_folder(int failure)
{
    list_failed[listing.folder]=failure;
    if(FM_RecipeListing_next(&listing))return;
    catalog_complete=!list_failed[0]&&!list_failed[1]&&listed_all[0]&&listed_all[1];
    step=SETTINGS_START;
}
/* The camera slept during the read: the same step again. */
static int interrupted(void)
{
    return job.state==FM_CARDIO_FAILED&&job.status==FM_CARDIO_INTERRUPTED;
}
/* The SD card the catalog came from, also while it cannot be read (after a
 * sleep), until another one replaces it. */
static FM_CardioMedium sd_card(void)
{
    if(!medium)return FM_CardioCurrentMedium();
    return FM_CardioCheckMedium(medium)==FM_CARDIO_STALE_MEDIUM?0:medium;
}
/* A hidden RECIPES reads and applies nothing; showing it resumes the work. */
void recipes_tick(void)
{
    const FM_CardioMedium now=sd_card();
    int card=now!=0,rc;
    if(FM_FEATURE_HIDDEN())return;
    if(card!=media_ready){
        card_changed=1;
        if(!card&&media_ready==1){
            power_on_read=0;
            names_cached=labels_booting=labels_dirty=0;memset(&boot_names,0,sizeof boot_names);
        }
        /* SD boot's settings copy precedes runtime card readiness. An
         * initial not-ready observation is not removal of that card. */
        media_ready=card;
        medium=now;
        if(!card){
            if(job.state==FM_CARDIO_BUSY)FM_Cardio_abandon(&job);
            operation=0;FM_SdCardTicket_close(&save_ticket);favorite_after_decode=0;
            recipes_status.busy=0;recipes_status.ready=0;recipes_status.count=0;
            recipes_status.current=-1;recipes_status.active=0;
            memset(recipes_files,0,sizeof recipes_files);cache_clear();memset(recipes_slots.file,0,sizeof recipes_slots.file);
            recipes_loaded_file[0]=0;slots_loaded=map_known=0;slots_booting=0;slots_absent=0;memset(&recipes_slots,0,sizeof recipes_slots);
            mapping_request=0;map_retries=retry_wait=0;map_dirty=0;
            FM_NativeSettingsReleaseTicket(&mapping_ticket);
            FM_NativeSettingsReleaseTicket(&active_ticket);
            FM_NativeSettingsReleaseTicket(&dirty_ticket);
            recipes_marks_clear();retry_pending=quiet_retry=0;recipes_status.generation++;
            catalog_complete=save_refused=0;
            list_retry=list_retries=list_wait=0;
        }else if(!operation){slots_booting=1;operation=OP_BOOT;step=START;recipes_status.busy=1;}
    }
    card=FM_Cardio_ready();
    /* Before the SD card closes only a requested change goes on. */
    if(FM_SdCardHold_active()){if(!operation||!save_ticket.open)return;}
    else if(!rec_idle())return;
    if(!power_on_checked){power_on_checked=1;if(!card)power_on_read=0;}
    if(!FM_SdCardHold_active()){recipes_menu_poll();recipes_leave_poll();recipes_preview_poll();}
    if(card&&slots_loaded)recipes_marks_poll();
    if(!operation&&card&&!slots_loaded&&retry_pending){
        if(retry_wait>0)--retry_wait;else{operation=OP_BOOT;step=START;if(!quiet_retry)recipes_status.busy=1;}
        return;
    }
    if(!operation&&card&&map_dirty){
        struct FM_SettingsTicketResult answer=FM_NativeSettingsAskTicket(&dirty_ticket);
        if(answer.state==FM_SETTINGS_SAVE_SAVED){
            FM_NativeSettingsReleaseTicket(&dirty_ticket);
            map_dirty=0;map_retries=0;saved_map=recipes_slots;
        }else if(!answer.requested||answer.state==FM_SETTINGS_SAVE_FAILED){
            if(retry_wait>0)--retry_wait;
            else{save_map(&dirty_ticket);if(map_retries<5)++map_retries;retry_wait=1<<map_retries;}
        }
        return;
    }
    if(!operation&&card&&slots_loaded&&list_retry){
        if(list_wait>0)--list_wait;else{list_retry=0;operation=OP_RELIST;step=START;}
        return;
    }
    if(!operation||!card)return;
    if(job.state==FM_CARDIO_BUSY&&FM_cardioActive==&job){if(++ticks>200){FM_Cardio_abandon(&job);finish(-6);}return;}
    ticks=0;
    if(FM_Cardio_busy())return;

    if(operation==OP_FIND){find_step();return;}
    if(step==START){
        if(operation==OP_BOOT||operation==OP_RELIST){boot_list();return;}
        if(operation==OP_ERASE){step=DELETE_WAIT;if(!FM_Cardio_delete(&job,medium,FM_RecipeFolder_path(folder_of(target)),pending_file))return;finish(-4);return;}
        if(operation==OP_ERASE_HIDDEN){step=ERASE_NEXT;return;}
        if(operation==OP_MOVE){
            const struct recipe *r=recipes_recipe(target);
            if(requested_place==RECIPES_FAVORITE&&!r){read_source(target);return;}
            rc=move_recipe(r?r:&pending_recipe);if(rc<0){finish(rc);return;}step=MAP_START;return;
        }
        if(operation==OP_CREATE){
            /* The live settings saved while a file is CURRENT keep its credits. */
            if(create_loads&&recipes_status.current>=0){read_source(recipes_status.current);return;}
            rc=choose_filename();if(rc<0){finish(rc);return;}
            rc=recipes_format(&pending_recipe,io,sizeof io);if(rc<0){finish(rc);return;}
            write_bytes=(unsigned int)rc;start_write(FM_RecipeFolder_path(FM_RECIPE_CSETTING),pending_file);return;
        }
        if (operation == OP_IMPORT_DOCUMENT) {
            rc = choose_filename();
            if (rc < 0) { finish(rc); return; }
            start_write(FM_RecipeFolder_path(FM_RECIPE_CSETTING),pending_file);
            return;
        }
        if(operation==OP_COPY){read_source(target);return;}
        if(operation==OP_WRITE||operation==OP_RENAME||operation==OP_PROTECT){read_source(target);return;}
        if(operation==OP_DECODE){read_source(target);return;}
        if(operation==OP_LIST){operation=OP_BOOT;boot_list();return;}
        finish(-22);return;
    }
    if(step==LISTING){
        enum FM_RecipeListed listed=FM_RecipeListing_poll(&listing);
        if(listed==FM_RECIPE_LISTING_FAILED&&interrupted())return;      /* the same folder again */
        if(listed==FM_RECIPE_LISTED)collect_folder(listing.folder);
        if(listed==FM_RECIPE_LISTED||listed==FM_RECIPE_LISTING_FAILED)advance_folder(listed!=FM_RECIPE_LISTED);
        return;
    }
    if(step==SETTINGS_START){
        struct x70_settings_file *const owners[]={&recipes_settings,&recipes_marks_settings};
        rc=FM_SettingsRequestRefresh(owners,sizeof owners/sizeof owners[0]);
        if(rc==-16)return;
        if(rc<0){retry(rc);return;}
        step=SETTINGS_WAIT;
        return;
    }
    if(step==SETTINGS_WAIT){
        rc=FM_SettingsRefreshStatus(&recipes_settings);
        if(!rc)return;
        if(rc<0){
            if(!slots_loaded&&map_retries<5){retry(rc);return;}
            slots_loaded=1;slots_booting=0;finish(rc);return;
        }
        map_retries=0;retry_pending=quiet_retry=0;slots_loaded=map_known=1;slots_booting=0;card_changed=0;
        if(recipes_slots.current[0])recipes_status.current=recipes_find_file(recipes_slots.current);
        cache_pin_roles();step=NAMES_START;next=0;
        memset(names_early,0,sizeof names_early);names_first=1;names_seek();return;
    }
    if(step==NAMES_START){
        if(next>=recipes_status.count){
            slots_booting=0;
            if(operation==OP_BOOT){if(power_on_read)resume_current();else forget_current();if(!list_failed[0]||!list_failed[1])power_on_read=0;}
            if(listed_all[0]&&listed_all[1])recipes_marks_prune();
            if(list_failed[0]||list_failed[1]){list_retry=1;if(list_retries<5)++list_retries;list_wait=1<<list_retries;}
            else list_retries=0;
            recipes_marks_refresh(1);
            /* Only a complete listing shows which files and pins exist. */
            if((operation==OP_BOOT||operation==OP_RELIST)&&!recipes_slots.stock_imported&&!list_failed[0]&&!list_failed[1]&&
               catalog_complete){
                operation=OP_IMPORT;import_slot=0;pending_slots=recipes_slots;step=IMPORT_NEXT;return;
            }
            finish(0);return;
        }
        if(!FM_Cardio_read(&job,FM_RecipeFolder_path(recipes_files[next].folder),recipes_files[next].file,io,RECIPES_TEXT_SIZE))step=NAME_WAIT;
        return;
    }
    if(step==NAME_WAIT){
        if(interrupted()){step=NAMES_START;return;}
        /* A failed read leaves this file's name empty and moves on (it used
         * to skip the next file too, and past the end the step never ended). */
        if(job.state==FM_CARDIO_DONE){
            int role=cache_role(next);
            publish_metadata(next,job.length);
            if((role<7&&recipes_slot_file(role+1)>=0)||(role==7&&recipes_status.current==next))
            {
                /* A file that was not read is read again when it is chosen. */
                rc=recipes_parse(&pending_recipe,io,job.length,0);
                if(rc>=0)cache_put(role,next,&pending_recipe);
                else if(rc!=-16)recipes_files[next].unreadable=1;
            }
        }
        if(names_first)names_early[next>>3]|=(unsigned char)(1<<(next&7));
        ++next;names_seek();step=NAMES_START;return;
    }
    if(step==SOURCE_WAIT){
        if(interrupted()){step=START;return;}
        if(operation==OP_CREATE){
            /* CURRENT's text is only for its credits: without it the save is plain. */
            int read=job.state==FM_CARDIO_DONE&&job.length>0&&job.length<RECIPES_TEXT_SIZE;
            rc=choose_filename();if(rc<0){finish(rc);return;}
            rc=-1;
            if(read){source[job.length]=0;rc=recipes_format_copy(&pending_recipe,source,recipes_files[recipes_status.current].file,io,sizeof io);}
            if(rc<0)rc=recipes_format(&pending_recipe,io,sizeof io);
            if(rc<0){finish(rc);return;}
            write_bytes=(unsigned int)rc;start_write(FM_RecipeFolder_path(FM_RECIPE_CSETTING),pending_file);return;
        }
        if(operation==OP_DECODE){
            rc=source_answer();
            if(rc>0){source[job.length]=0;rc=recipes_parse(&pending_recipe,source,job.length,0);}
            else rc=rc?-16:-4;
            if(rc==-16){read_again();return;}
            if(rc<0){recipes_files[target].unreadable=1;finish(-4);return;}
            cache_put(cache_role(target),target,&pending_recipe);finish(0);return;
        }
        if(job.state!=FM_CARDIO_DONE||job.length<=0||job.length>=RECIPES_TEXT_SIZE){finish(-4);return;}
        source[job.length]=0;
        if(operation==OP_MOVE){
            if(recipes_parse(&pending_recipe,source,job.length,0)<0){finish(-4);return;}
            rc=move_recipe(&pending_recipe);if(rc<0){finish(rc);return;}step=MAP_START;return;
        }
        if(operation==OP_COPY){
            char original[13];
            if(!copy_values&&recipes_parse(&pending_recipe,source,job.length,0)<0){finish(-4);return;}
            recipes_remix_name(pending_name,pending_recipe.name);strcpy(pending_recipe.name,pending_name);
            pending_recipe.protected=0;
            strcpy(original,recipes_files[target].file);
            rc=choose_filename();if(rc<0){finish(rc);return;}
            rc=recipes_format_copy(&pending_recipe,source,original,io,sizeof io);if(rc<0){finish(rc);return;}
            write_bytes=(unsigned int)rc;start_write(FM_RecipeFolder_path(FM_RECIPE_CSETTING),pending_file);return;
        }
        if(operation==OP_RENAME){
            rc=recipes_rename_file(source,pending_name,io,sizeof io);
        }else if(operation==OP_PROTECT){
            if(recipes_parse(&pending_recipe,source,job.length,0)<0){finish(-4);return;}
            pending_recipe.protected=requested_slot?1:0;
            rc=recipes_format_file(&pending_recipe,source,io,sizeof io);
        }else{
            rc=recipes_format_file(&pending_recipe,source,io,sizeof io);
        }
        if(rc<0){finish(rc);return;}
        write_bytes=(unsigned int)padded(rc,recipes_files[target].file[0]?job.length:0);
        if((int)write_bytes<0){finish((int)write_bytes);return;}
        start_replace(FM_RecipeFolder_path(recipes_files[target].folder),recipes_files[target].file,recipes_files[target].file[0]?job.length:0);return;
    }
    if(step==WRITE_WAIT){
        if(job.state==FM_CARDIO_BUSY)return;
        /* The camera slept during the write: all of it again, from the start. */
        if(interrupted()){start_replace(write_folder,write_file,write_previous);return;}
        if(job.state!=FM_CARDIO_DONE){finish(-4);return;}
        if(operation==OP_CREATE||operation==OP_COPY||operation==OP_IMPORT||operation==OP_IMPORT_DOCUMENT){
            int index=recipes_status.count;
            if(index>=RECIPES_FILES_MAX){finish(-5);return;}
            strcpy(recipes_files[index].file,pending_file);recipes_files[index].folder=0;
            recipes_status.count=index+1;publish_metadata(index,(int)write_bytes);
            target=index;
        }else if(operation==OP_RENAME){
            strcpy(recipes_files[target].name,pending_name);
            if(recipes_recipe(target)){struct recipe *r=(struct recipe *)recipes_recipe(target);strcpy(r->name,pending_name);}
        }else if(operation==OP_PROTECT){
            recipes_files[target].protected=(unsigned char)(requested_slot?1:0);
            if(recipes_recipe(target)){struct recipe *r=(struct recipe *)recipes_recipe(target);r->protected=requested_slot?1:0;}
        }else{
            publish_metadata(target,(int)write_bytes);
            /* A saved file is the resident recipe now. */
            if(operation==OP_WRITE)publish_recipe(target,&pending_recipe);
        }
        if(operation==OP_IMPORT){
            cache_put(import_slot,target,&pending_recipe);
            strcpy(pending_slots.file[import_slot++],recipes_files[target].file);
            recipes_marks_refresh(1);step=IMPORT_NEXT;return;
        }
        if((operation==OP_CREATE||operation==OP_COPY)&&requested_slot){
            if(recipes_parse(&pending_recipe,io,(int)write_bytes,0)<0){finish(-4);return;}
            mirror_slot=requested_slot;
            pending_slots=recipes_slots;
            {int i;for(i=0;i<7;++i)if(FM_RecipeName_equal(pending_slots.file[i],recipes_files[target].file))pending_slots.file[i][0]=0;}
            strcpy(pending_slots.file[requested_slot-1],recipes_files[target].file);
            if(operation==OP_CREATE&&!copy_values&&create_loads)pending_slots.active=requested_slot;
            else if(pending_slots.active==requested_slot)pending_slots.active=0;
        }
        if(operation==OP_WRITE){int slot=recipes_slot(target);if(slot){rc=recipes_write_stock(&pending_recipe,slot);if(rc<0){finish(rc);return;}}}
        if(operation==OP_CREATE||operation==OP_COPY||operation==OP_MOVE||operation==OP_ERASE||operation==OP_ERASE_HIDDEN||operation==OP_PROTECT||operation==OP_RENAME||operation==OP_WRITE)step=MAP_START;
        else finish(0);
        return;
    }
    if(step==IMPORT_NEXT){
        /* Each unpinned C slot whose values are not a new camera's becomes
         * CUSTOM N in CSETTING, pinned to N. The SD card records the copy
         * once, so a C number unpinned later stays unpinned. */
        for(;import_slot<7;++import_slot){
            if(pending_slots.file[import_slot][0])continue;
            if(recipes_status.count>=RECIPES_FILES_MAX)break;
            strcpy(pending_name,"CUSTOM 1");pending_name[7]=(char)('1'+import_slot);
            if(recipes_stock_default(import_slot+1))continue;
            if(recipes_capture_stock(&pending_recipe,pending_name,import_slot+1)<0)continue;
            if(choose_filename()<0)break;
            rc=recipes_format(&pending_recipe,io,sizeof io);if(rc<0)continue;
            write_bytes=(unsigned int)rc;start_write(FM_RecipeFolder_path(FM_RECIPE_CSETTING),pending_file);return;
        }
        pending_slots.stock_imported=import_slot==7;
        step=MAP_START;return;
    }
    if(step==DELETE_WAIT){
        if(job.state==FM_CARDIO_BUSY)return;
        if(job.state!=FM_CARDIO_DONE){finish(-4);return;}
        remove_catalog(target);
        if(operation==OP_ERASE_HIDDEN){erase_next=0;step=ERASE_NEXT;return;}
        step=MAP_START;return;
    }
    if(step==ERASE_NEXT){
        int i;
        for(i=erase_next;i<recipes_hidden_files.count;++i){
            int index=recipes_find_file(recipes_hidden_files.file[i]);
            if(index<0){recipes_marks_forget(recipes_hidden_files.file[i]);erase_next=0;break;}
            if(recipes_files[index].protected)continue;
            target=index;erase_next=0;pending_file[0]=0;strcpy(pending_file,recipes_files[index].file);
            step=DELETE_WAIT;if(!FM_Cardio_delete(&job,medium,FM_RecipeFolder_path(recipes_files[index].folder),pending_file))return;finish(-4);return;
        }
        step=MAP_START;return;
    }
    if(step==MAP_START){
        pending_slots.current[0]=0;
        if(operation==OP_CREATE&&create_loads){
            strcpy(pending_slots.current,recipes_files[target].file);
            pending_slots.active=requested_slot;
        }else if(recipes_status.current>=0&&recipes_status.current<recipes_status.count)
            strcpy(pending_slots.current,recipes_files[recipes_status.current].file);
        pending_slots.auto_update=recipes_auto_update;
        /* A rename or a library create leaves the map alone: writing it would
         * cost another SD replace for no change. */
        if(!memcmp(&pending_slots,&recipes_slots,sizeof pending_slots)){
            if(mirror_slot){
                rc=recipes_write_stock(&pending_recipe,mirror_slot);
                if(rc<0){finish(rc);return;}
            }
            mapping_request=0;step=MAP_WAIT;return;
        }
        mapping_request=1;step=MAP_WAIT;save_map(&mapping_ticket);return;
    }
    if(step==MAP_WAIT){
        if(mapping_request){
            struct FM_SettingsTicketResult answer=FM_NativeSettingsAskTicket(&mapping_ticket);
            if(answer.state==FM_SETTINGS_SAVE_PENDING)return;
            mapping_request=0;
            FM_NativeSettingsReleaseTicket(&mapping_ticket);
            if(answer.state==FM_SETTINGS_SAVE_FAILED){
                if(mirror_error||operation==OP_ERASE||operation==OP_ERASE_HIDDEN){
                    recipes_slots=pending_slots;recipes_status.active=recipes_slots.active;map_dirty=1;retry_wait=0;
                    FM_NativeSettingsReleaseTicket(&dirty_ticket);
                }
                finish(answer.failure==FM_SETTINGS_CAPACITY?-28:answer.failure==FM_SETTINGS_CODEC?-22:-4);return;
            }
            if(mirror_error){finish(mirror_error);return;}
            if(mirror_slot){
                rc=recipes_write_stock(&pending_recipe,mirror_slot);
                if(rc<0){
                    /* The native slot retained its prior values. Restore that
                     * assignment on the SD card before reporting the failure. */
                    mirror_error=rc;
                    pending_slots=recipes_slots;
                    mapping_request=1;save_map(&mapping_ticket);
                    return;
                }
            }
            slots_absent=0;recipes_slots=saved_map=pending_slots;recipes_auto_update=recipes_slots.auto_update;
            recipes_status.active=recipes_slots.active;
        }
        if(operation==OP_CREATE&&create_loads&&recipes_status.current!=target){
            recipes_cache_current(target);
            cache_put(7,target,&pending_recipe);
        }
        if(mirror_slot){
            int slot=mirror_slot;
            mirror_slot=0;
            /* A displaced CURRENT still belongs to the library. Keep its
             * decoded values before its old favorite cache entry is reused. */
            if(recipes_status.current>=0&&recipes_documents[slot-1].valid&&
               recipes_documents[slot-1].index==recipes_status.current&&recipes_status.current!=target)
                cache_put(7,recipes_status.current,&recipes_documents[slot-1].recipe);
            cache_pin_roles();
            cache_put(slot-1,target,&pending_recipe);
            if(operation==OP_MOVE&&recipes_hidden_set(target,0))hidden_changed=1;
        }
        if(hidden_changed){hidden_changed=0;recipes_marks_save();}
        if(recipes_marks_save_pending()){marks_waiting=1;return;}
        marks_waiting=0;
        recipes_recall_publish(recipes_status.active?recipes_status.active-1:7);
        recipes_marks_refresh(1);finish(0);return;
    }
}

/* recipes_tick as work (lib/event/README.md, "Polls to convert"): the events
 * that can give it work schedule it, and a run schedules the next one
 * PERIOD_MS later only while work is pending: an operation, a card change, a
 * save or a retry, or a menu follow-up. Retries and the abandon deadline are
 * counted in these runs. */
#define PERIOD_MS 300
#define IMPORT_STEP_MS 20
static int pending(void)
{
    int card=FM_Cardio_ready();
    struct FM_SettingsTicketResult dirty=FM_NativeSettingsAskTicket(&dirty_ticket);
    int waiting=step==MAP_WAIT&&((mapping_request&&
        FM_NativeSettingsAskTicket(&mapping_ticket).state==FM_SETTINGS_SAVE_PENDING)||
        (marks_waiting&&recipes_marks_save_pending()));
    return (operation&&!waiting)||(sd_card()!=0)!=media_ready||
           (card&&!slots_loaded&&retry_pending)||(card&&slots_loaded&&list_retry)||
           (card&&map_dirty&&(!dirty.requested||dirty.state!=FM_SETTINGS_SAVE_PENDING))||
           (card&&recipes_marks_pending())||recipes_menu_pending()||recipes_preview_waiting();
}
static void run(void);
FM_WORK_DEFINE(recipes_work,run,FM_PHASE_OVERLAYS);
static void run(void)
{
    /* Hidden, recipes_tick does nothing, so pending() never clears: stop
     * until FM_FeaturesChanged shows the feature again. */
    if (FM_FEATURE_HIDDEN()) return;
    recipes_tick();
    if (pending()) {
        /* An imported document has a few steps with no SD card
         * completion between them. Continue those promptly when the SD card
         * is free. */
        unsigned int delay = (FM_SdCardHold_active() || (operation == OP_IMPORT_DOCUMENT && rec_idle())) &&
            !FM_Cardio_busy() ? IMPORT_STEP_MS : PERIOD_MS;
        (void)FM_Work_scheduleAfter(&recipes_work, delay);
    }
}
void recipes_wake(void){(void)FM_Work_schedule(&recipes_work);}
static void settings_changed(const struct FM_SettingsChanged *event)
{ if(x70_settings_runtime.not_saved||event->file==&recipes_settings||event->file==&recipes_marks_settings)recipes_wake(); }
static void settings_saved(const struct FM_SettingsSaved *event)
{ if(x70_settings_runtime.not_saved||event->file==&recipes_settings||event->file==&recipes_marks_settings)recipes_wake(); }
static void card_job_completed(const struct FM_CardJobCompleted *event)
{
    if (event->job == &job && READ(operation) == OP_IMPORT_DOCUMENT)
        (void)FM_Work_scheduleAfter(&recipes_work, 0);
    else
        recipes_wake();
}
FM_ON(FM_SettingsChanged,settings_changed);
static void sd_card_closing(void) { if (save_ticket.open) (void)FM_Work_scheduleAfter(&recipes_work, 0); }
FM_ON(FM_SdCardClosing, sd_card_closing);
FM_ON(FM_SettingsSaved,settings_saved);
FM_ON(FM_CardJobCompleted,card_job_completed);
FM_ON_WORK(FM_CardChanged,recipes_work);
FM_ON_WORK(FM_CameraStateChanged,recipes_work);
FM_ON_WORK(FM_FeaturesChanged,recipes_work);

static int boot_loading(void){return operation==OP_BOOT&&recipes_status.busy;}
static struct FM_CardioPacer recipes_pacer={boot_loading,recipes_tick,2,0};
X70_SHARED static struct FM_CardioFolder recipe_folders[FM_RECIPE_FOLDERS];
/* The next listing after the operation under way reads both folders again. */
static void read_recipes_again(struct FM_CardioFolder *folder)
{
    (void)folder;
    if(media_ready!=1||(operation==OP_BOOT&&step==START))return;    /* nothing read yet */
    list_retry=1;list_wait=0;
    recipes_wake();
}
void recipes_boot(void)
{
    for(int folder=0;folder<FM_RECIPE_FOLDERS;++folder){
        recipe_folders[folder].folder=FM_RecipeFolder_path(folder);recipe_folders[folder].pattern="*.*";
        FM_Cardio_watchFolder(&recipe_folders[folder],read_recipes_again);
    }
    memset(&recipes_status,0,sizeof recipes_status);memset(&recipes_slots,0,sizeof recipes_slots);
    memset(recipes_files,0,sizeof recipes_files);cache_clear();recipes_loaded_file[0]=0;
    recipes_status.current=-1;recipes_status.active=0;recipes_auto_update=0;
    labels_booting=1;labels_dirty=0;
    recipes_recall_publish(7);slots_loaded=map_known=0;slots_absent=0;slots_booting=1;map_retries=retry_wait=0;power_on_read=1;power_on_checked=0;
    FM_NativeSettingsReleaseTicket(&active_ticket);
    FM_NativeSettingsReleaseTicket(&dirty_ticket);
    FM_NativeSettingsReleaseTicket(&mapping_ticket);mapping_request=0;
    retry_pending=quiet_retry=0;map_dirty=0;memset(&saved_map,0,sizeof saved_map);
    catalog_complete=save_refused=0;card_changed=0;
    recipes_settings.ready=slots_ready;x70_settings_start(&recipes_settings,300);
    recipes_marks_clear();recipes_marks_settings.ready=slots_ready;x70_settings_start(&recipes_marks_settings,300);
    favorite_after_decode=0;job.state=FM_CARDIO_IDLE;operation=OP_BOOT;step=START;media_ready=-1;medium=0;recipes_status.busy=1;
    recipes_wake();
    (void)FM_CardioPace_register(&recipes_pacer);
    (void)x70_menu_post(recipes_repair_preview_effect);
}
FM_ON(FM_BootBackground,recipes_boot);
