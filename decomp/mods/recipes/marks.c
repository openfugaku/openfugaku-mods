/* Places: C1..C7 favorites, HIDDEN, and LIBRARY for everything else.
 *
 * The pin map lives in SETTINGS.JSN's "recipes" section (card.c); this file
 * owns the hidden set in "recipe_marks" and the library views the Menu part
 * reads. A file is in at most one place: a pin wins over a stored hidden mark.
 * Nothing here allocates: the view tables are static and rebuilt when the
 * catalog, a pin or a hidden mark changes. */
#include <string.h>
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_cardio.h"
#include "recipes.h"
#include "fm_recipe_places.h"
#include "film_sims.h"
#include "fm_films.h"

X70_SHARED unsigned int recipes_marks_refusals;
X70_SHARED struct recipes_mark_set recipes_hidden_files;

#define VIEWS 5
static unsigned char view_members[VIEWS][RECIPES_FILES_MAX];
static int view_counts[VIEWS];
static unsigned char film_members[RECIPES_FILES_MAX];
static struct film_group { short film; unsigned char first, count; } film_groups[RECIPES_FILES_MAX];
static int film_group_count, film_member_count;
static char authors[RECIPES_AUTHORS_MAX][RECIPES_NAME_MAX + 1];
static unsigned char author_members[RECIPES_FILES_MAX];
static struct author_group { unsigned char author, first, count; } author_groups[RECIPES_AUTHORS_MAX + 1];
static int author_group_count, author_member_count;

static int valid_index(int index)
{ return index >= 0 && index < recipes_status.count && index < RECIPES_FILES_MAX; }
static int find(const struct recipes_mark_set *set, const char *file)
{
    int i;
    for (i = 0; i < set->count; ++i) if (FM_RecipeName_equal(set->file[i], file)) return i;
    return -1;
}
/* 1 changed, 0 unchanged, -28 full (recorded). */
static int put(struct recipes_mark_set *set, const char *file, int on)
{
    int i = find(set, file);
    if (on) {
        if (i >= 0) return 0;
        if (set->count >= RECIPES_MARKS_MAX) { recipes_marks_refusals |= RECIPES_REFUSED_FULL; return -28; }
        strcpy(set->file[set->count++], file);
        return 1;
    }
    if (i < 0) return 0;
    memmove(set->file[i], set->file[i + 1], (unsigned int)(set->count - i - 1) * sizeof set->file[0]);
    memset(set->file[--set->count], 0, sizeof set->file[0]);
    return 1;
}

int recipes_slot(int index)
{
    int i;
    if (!valid_index(index)) return 0;
    for (i = 0; i < 7; ++i)
        if (recipes_slots.file[i][0] && FM_RecipeName_equal(recipes_slots.file[i], recipes_files[index].file)) return i + 1;
    return 0;
}
int recipes_slot_file(int slot)
{
    if (slot < 1 || slot > 7 || !recipes_slots.file[slot - 1][0]) return -1;
    return recipes_find_file(recipes_slots.file[slot - 1]);
}
int recipes_place(int index)
{
    if (!valid_index(index)) return RECIPES_LIBRARY;
    if (recipes_slot(index)) return RECIPES_FAVORITE;
    return find(&recipes_hidden_files, recipes_files[index].file) >= 0 ? RECIPES_HIDDEN : RECIPES_LIBRARY;
}
int recipes_is_hidden(int index) { return valid_index(index) && recipes_place(index) == RECIPES_HIDDEN; }
int recipes_marks_named(const char *file) { return find(&recipes_hidden_files, file) >= 0; }

/* ---- Library views ---------------------------------------------------- */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int name_compare(int a, int b)
{
    const char *x = recipes_files[a].name[0] ? recipes_files[a].name : recipes_files[a].file;
    const char *y = recipes_files[b].name[0] ? recipes_files[b].name : recipes_files[b].file;
    while (*x && *y) {
        int cx = lower((unsigned char)*x++), cy = lower((unsigned char)*y++);
        if (cx != cy) return cx < cy ? -1 : 1;
    }
    if (*x != *y) return *x ? 1 : -1;
    return strcmp(recipes_files[a].file, recipes_files[b].file);
}
static void sort_names(unsigned char *items, int count)
{
    int i, j;
    for (i = 1; i < count; ++i) {
        unsigned char item = items[i];
        for (j = i; j > 0 && name_compare(item, items[j - 1]) < 0; --j) items[j] = items[j - 1];
        items[j] = item;
    }
}
static int text_compare(const char *x, const char *y)
{
    while (*x && *y) {
        int cx = lower((unsigned char)*x++), cy = lower((unsigned char)*y++);
        if (cx != cy) return cx < cy ? -1 : 1;
    }
    return *x ? 1 : *y ? -1 : 0;
}
/* The id of an author, adding it to the table. A name no catalog file uses
 * any more gives up its entry. */
int recipes_author_id(const char *author)
{
    int i, k, n = recipes_status.count, unused = -1;
    if (!author || !author[0]) return 0;
    if (n > RECIPES_FILES_MAX) n = RECIPES_FILES_MAX;
    for (i = 0; i < RECIPES_AUTHORS_MAX; ++i) if (!strcmp(authors[i], author)) return i + 1;
    for (i = 0; i < RECIPES_AUTHORS_MAX && unused < 0; ++i) {
        for (k = 0; k < n && recipes_files[k].author != i + 1; ++k);
        if (k == n) unused = i;
    }
    if (unused < 0 || strlen(author) > RECIPES_NAME_MAX) return 0;
    strcpy(authors[unused], author);
    return unused + 1;
}
const char *recipes_author_name(int id) { return id > 0 && id <= RECIPES_AUTHORS_MAX ? authors[id - 1] : ""; }
/* Groups in author order, no author last; each group's files by name. */
static void build_author_groups(const unsigned char *library, int count)
{
    unsigned char order[RECIPES_AUTHORS_MAX + 1];
    int used = 0, i, j, g;
    author_group_count = author_member_count = 0;
    for (i = 1; i <= RECIPES_AUTHORS_MAX; ++i) {
        for (j = 0; j < count && recipes_files[library[j]].author != i; ++j);
        if (j == count) continue;
        for (j = used++; j > 0 && text_compare(authors[i - 1], authors[order[j - 1] - 1]) < 0; --j) order[j] = order[j - 1];
        order[j] = (unsigned char)i;
    }
    order[used++] = 0;
    for (g = 0; g < used; ++g) {
        int first = author_member_count;
        for (i = 0; i < count; ++i)
            if (recipes_files[library[i]].author == order[g]) author_members[author_member_count++] = library[i];
        if (author_member_count == first) continue;
        sort_names(author_members + first, author_member_count - first);
        author_groups[author_group_count].author = order[g];
        author_groups[author_group_count].first = (unsigned char)first;
        author_groups[author_group_count++].count = (unsigned char)(author_member_count - first);
    }
}
/* A film's canonical or file name, valid until the next call; 0 for a film that has none. */
const char *recipes_film_name(int film)
{
    static char name[FM_FILMS_IDENTITY];
    return film >= 0 && FM_Films_identity((FM_FilmId)film, name) ? name : 0;
}
static int film_is_mono(short film)
{
    const char *name = recipes_film_name(film);
    const char *p;
    if (film >= 7 && film <= 10) return 1;
    if (!name) return 0;
    for (p = name; *p; ++p) {
        if (!strncmp(p, "mono", 4) || !strncmp(p, "acros", 5) || !strncmp(p, "sepia", 5)) return 1;
    }
    return 0;
}
static int film_is_custom(short film) { return film >= FILM_FIRST; }

/* Film group order: the familiar popularity order first, then the picker's
 * order, then any other film in first-seen order; no film last. */
static const short popular_films[] = {
    13, FILM_FIRST + 1, 213, FILM_FIRST + 3, FILM_FIRST + 4, FILM_FIRST, FILM_FIRST + 2,
    0, 3, 1, 12, 11, 208, 209, 210, 211, 7, 9, 8, 10, 5,
};
#define POPULAR_COUNT ((int)(sizeof popular_films / sizeof popular_films[0]))
#define OTHER_RANK 32
static short picker_ids[FILM_CHOICE_CAPACITY];
static int picker_count;
static void read_picker(void)
{
    int n = 0;
    while (n < FILM_CHOICE_CAPACITY - 1 && film_children[2 * n] != FILM_CHOICE_END) {
        unsigned int key = film_children[2 * n];
        picker_ids[n++] = (short)(key >= FILM_FIRST + FILM_COUNT ? (int)(key - FILM_FIRST - FILM_COUNT + FILM_USER_FIRST) : (int)key);
    }
    picker_count = n;
}
static int film_rank(short film, const short *unlisted, int unlisted_count)
{
    int k, rank = 255;
    if (film < 0) return 255;
    for (k = 0; k < picker_count && k < 128; ++k) if (picker_ids[k] == film) { rank = OTHER_RANK + k; break; }
    for (k = 0; k < POPULAR_COUNT; ++k) if (popular_films[k] == film) { rank = k; break; }
    if (rank == 255) {
        for (k = 0; k < unlisted_count && unlisted[k] != film; ++k);
        rank = 160 + (k < 93 ? k : 93);
    }
    return rank;
}
static void build_views(void)
{
    unsigned char library[RECIPES_FILES_MAX];
    short unlisted[94];
    unsigned char rank[RECIPES_FILES_MAX];
    int n = recipes_status.count, i, count = 0, unlisted_count = 0, g;
    if (n > RECIPES_FILES_MAX) n = RECIPES_FILES_MAX;
    memset(view_counts, 0, sizeof view_counts);
    memset(film_groups, 0, sizeof film_groups);
    film_group_count = 0;
    read_picker();
    for (i = 0; i < n; ++i) if (recipes_place(i) == RECIPES_LIBRARY) library[count++] = (unsigned char)i;
    for (i = 0; i < VIEWS; ++i) {
        int m = 0, k;
        for (k = 0; k < count; ++k) {
            int index = library[k];
            short film = recipes_files[index].film;
            int keep = i == 0 || (i == 1 && !film_is_mono(film)) ||
                       (i == 2 && film_is_mono(film)) || (i == 3 && film_is_custom(film)) ||
                       (i == 4 && !recipes_files[index].original);
            if (keep) view_members[i][m++] = (unsigned char)index;
        }
        sort_names(view_members[i], m);
        view_counts[i] = m;
    }
    /* Rank each library file, then emit groups in rank order. */
    for (i = 0; i < count; ++i) {
        short film = recipes_files[library[i]].film;
        int k, r;
        for (k = 0; k < unlisted_count && unlisted[k] != film; ++k);
        if (film >= 0 && k == unlisted_count && unlisted_count < (int)(sizeof unlisted / sizeof unlisted[0])) unlisted[unlisted_count++] = film;
        r = film_rank(film, unlisted, unlisted_count);
        rank[library[i]] = (unsigned char)r;
    }
    { int r; for (r = 0; r < 256 && film_group_count < RECIPES_FILES_MAX; ++r) {
        int start = film_group_count ? film_groups[film_group_count - 1].first + film_groups[film_group_count - 1].count : 0;
        int members = 0;
        short film = 0;
        for (i = 0; i < count; ++i) if (rank[library[i]] == r) {
            if (!members) film = recipes_files[library[i]].film;
            film_members[start + members] = library[i];
            ++members;
        }
        if (!members) continue;
        g = film_group_count++;
        film_groups[g].film = film;
        film_groups[g].first = (unsigned char)start;
        film_groups[g].count = (unsigned char)members;
    } }
    /* film_members is currently in rank order; sort each group by name. */
    for (g = 0; g < film_group_count; ++g) sort_names(film_members + film_groups[g].first, film_groups[g].count);
    film_member_count = film_group_count ? film_groups[film_group_count - 1].first + film_groups[film_group_count - 1].count : 0;
    build_author_groups(library, count);
}
int recipes_view_count(int view) { return view >= 0 && view < VIEWS ? view_counts[view] : 0; }
int recipes_view_member(int view, int position)
{ return view >= 0 && view < VIEWS && position >= 0 && position < view_counts[view] ? view_members[view][position] : -1; }
int recipes_film_group_count(void) { return film_group_count; }
int recipes_film_group(int group, int *film, int *first, int *count)
{
    if (group < 0 || group >= film_group_count) return -1;
    if (film) *film = film_groups[group].film;
    if (first) *first = film_groups[group].first;
    if (count) *count = film_groups[group].count;
    return 0;
}
int recipes_film_group_member(int position)
{ return position >= 0 && position < film_member_count ? film_members[position] : -1; }
int recipes_author_group_count(void) { return author_group_count; }
int recipes_author_group(int group, int *author, int *first, int *count)
{
    if (group < 0 || group >= author_group_count) return -1;
    if (author) *author = author_groups[group].author;
    if (first) *first = author_groups[group].first;
    if (count) *count = author_groups[group].count;
    return 0;
}
int recipes_author_group_member(int position)
{ return position >= 0 && position < author_member_count ? author_members[position] : -1; }

void recipes_marks_refresh(int layout) { (void)layout; build_views(); }

/* ---- Hidden set ------------------------------------------------------ */
#define MARKS_TEXT (RECIPES_MARKS_MAX * 13)
static char decode_names[MARKS_TEXT + 13];
static X70_SHARED char queued_names[MARKS_TEXT + 13],writing_names[MARKS_TEXT + 13];
static struct recipes_mark_set fresh;
static X70_SHARED struct FM_NativeSettingsTicket marks_ticket;
static int retry_wait, retries;
/* The favorites and order lists are other cameras': not read. */
static int add_hidden(enum FM_RecipeMark mark, const char *file)
{
    (void)mark;
    if (find(&fresh, file) >= 0) return -22;
    if (fresh.count == RECIPES_MARKS_MAX) return -28;
    strcpy(fresh.file[fresh.count++], file);
    return 0;
}
/* A refused section hides nothing and still counts as applied: card.c loads
 * the catalog and the pins only when both sections refresh. */
int recipes_marks_decode(const char *text, int length)
{
    int result;
    memset(&fresh, 0, sizeof fresh);
    result = FM_RecipeMarks_decode(text, length, 1u << FM_RECIPE_HIDDEN,
                                   decode_names, sizeof decode_names, add_hidden);
    if (result == -16) return result;
    if (result < 0) {
        recipes_marks_refusals |= RECIPES_REFUSED_LIST;
        memset(&fresh, 0, sizeof fresh);
    }
    recipes_hidden_files = fresh;
    build_views();
    return 1;
}
static void capture_names(void *out)
{
    char *names=out;
    int i, used = 0;
    for (i = 0; i < recipes_hidden_files.count && i < RECIPES_MARKS_MAX; ++i) {
        int n = (int)strlen(recipes_hidden_files.file[i]);
        if (i) names[used++] = ' ';
        memcpy(names + used, recipes_hidden_files.file[i], (unsigned int)n);
        used += n;
    }
    names[used] = 0;
}
static int encode(const void *input,struct x70_json_writer *writer)
{
    const char *names=input;
    x70_json_text(writer, "{");
    if (*names) {
        x70_json_text(writer, "\"hidden\":");
        x70_json_quote(writer, names, sizeof writing_names);
    }
    x70_json_text(writer, "}");
    return writer->error;
}
static const struct FM_NativeSettingsCapture marks_capture={
    queued_names,writing_names,sizeof queued_names,capture_names,encode,
};
X70_SHARED struct x70_settings_file recipes_marks_settings =
    X70_SETTINGS_SECTION("recipe_marks", recipes_marks_decode, 0, 0, 0, 0, .capture=&marks_capture);

static void save_marks(void)
{
    FM_NativeSettingsReleaseTicket(&marks_ticket);
    FM_NativeSettingsRequestSave(&recipes_marks_settings,&marks_ticket);
}
void recipes_marks_save(void) { save_marks(); retries = retry_wait = 0; recipes_wake(); }
int recipes_marks_save_pending(void)
{
    struct FM_SettingsTicketResult answer=FM_NativeSettingsAskTicket(&marks_ticket);
    return answer.requested&&answer.state==FM_SETTINGS_SAVE_PENDING;
}
int recipes_marks_forget(const char *file)
{
    int changed = put(&recipes_hidden_files, file, 0);
    if (changed) build_views();
    return changed;
}
void recipes_marks_clear(void)
{
    memset(&recipes_hidden_files, 0, sizeof recipes_hidden_files);
    memset(view_counts, 0, sizeof view_counts);
    memset(film_groups, 0, sizeof film_groups);
    film_group_count = film_member_count = 0;
    author_group_count = author_member_count = 0;
    FM_NativeSettingsReleaseTicket(&marks_ticket);
}
void recipes_marks_prune(void)
{
    int i;
    for (i = 0; i < recipes_hidden_files.count;)
        { int index = recipes_find_file(recipes_hidden_files.file[i]);
          if (index < 0 || recipes_slot(index)) put(&recipes_hidden_files, recipes_hidden_files.file[i], 0); else ++i; }
    build_views();
}

int recipes_marks_pending(void)
{
    struct FM_SettingsTicketResult answer=FM_NativeSettingsAskTicket(&marks_ticket);
    return answer.state==FM_SETTINGS_SAVE_FAILED&&
           answer.failure!=FM_SETTINGS_NO_MEDIUM&&answer.failure!=FM_SETTINGS_STALE_MEDIUM;
}

/* SETTINGS.JSN retry, on a recipes run while the SD card is present. */
void recipes_marks_poll(void)
{
    if (!recipes_marks_pending()) return;
    if (retry_wait > 0) { --retry_wait; return; }
    save_marks();
    if (retries < 5) ++retries;
    retry_wait = 1 << retries;
}

/* Used by card.c when a place changes. Returns 1 when the hidden set moved. */
int recipes_hidden_set(int index, int hidden)
{
    if (!valid_index(index)) return 0;
    return put(&recipes_hidden_files, recipes_files[index].file, hidden);
}

