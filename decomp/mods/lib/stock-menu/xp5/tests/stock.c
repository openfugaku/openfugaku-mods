/* A stand-in for stock's menu nodes, laid out as stock lays them out: a
 * registry of menus, nodes with {key, child} rows up to the row-end key, and
 * one record of twelve 8-byte fields a row. */
#include <assert.h>
#include "fm_menu_xp5.h"
#include "stock.h"

enum { END = FM_MENU_END_KEY };

static struct fm_menu_node still, playback, quality_tab, setup_tab, play_tab, film, acros, quality, grain, sub,
    pointer, empty, movie, movie_tab, page_a, page_b, network_tab;

/* Each record: title, value, label, help; the eight fields after them hold
 * what stock's other readers use and are filled to be told apart. */
#define RECORD(title, value, label, help) {title, value, label, help, 91, 92, 93, 94, 95, 96, 97, 98}
static uint64_t still_records[][12] = {RECORD(0, 0, 0, 0), RECORD(0, 0, 0, 0)};
static uint64_t quality_tab_records[][12] = {
    RECORD(0x34e, 501, 0, 601), RECORD(0x34e, 502, 602, 0), RECORD(0x34e, 503, 0, 0), RECORD(0x34e, 504, 0, 0),
    RECORD(0x34e, 505, 0, 0), RECORD(0x34e, 505, 0, 0), RECORD(0x34e, 506, 0, 0), RECORD(0x34e, 507, 0, 0),
    RECORD(0x34e, 508, 0, 0),
};
static uint64_t setup_tab_records[][12] = {RECORD(0x351, 520, 0, 0)};
static uint64_t play_tab_records[][12] = {RECORD(0x353, 530, 0, 0)};
static uint64_t movie_records[][12] = {RECORD(0, 0, 0, 0)};
static uint64_t movie_tab_records[][12] = {RECORD(0x352, 509, 0, 0)};
static uint64_t film_records[][12] = {
    RECORD(700, ART | 0x10, 701, 702), RECORD(700, ART | 0x11, 703, 0), RECORD(700, 0, 0, 0),
};
static uint64_t acros_records[][12] = {
    RECORD(710, ART | 0x20, 711, 0), RECORD(710, ART | 0x21, 712, 0), RECORD(710, ART | 0x22, 713, 0),
};
static uint64_t quality_records[][12] = {
    RECORD(720, 721, 722, 723), RECORD(720, 724, 725, 0), RECORD(720, 726, 0, 0),
};
static uint64_t grain_records[][12] = {RECORD(730, 0, 0, 731), RECORD(730, 0, 0, 0)};
static uint64_t sub_records[][12] = {RECORD(740, 0, 741, 0), RECORD(740, 0, 0, 742)};
/* A value field stock fills with an address, as CLARITY's is. */
static uint64_t pointer_records[][12] = {RECORD(750, 0x1ff000001ull, 0, 0)};

static struct fm_menu_row still_rows[] = {{287, 0, &quality_tab}, {300, 0, &setup_tab}, {END, 0, 0}};
static struct fm_menu_row playback_rows[] = {{302, 0, &play_tab}, {END, 0, 0}};
/* A movie menu whose one tab lists the still menu's IMAGE QUALITY setting
 * again, as stock's movie menu lists settings both menus have. */
static struct fm_menu_row movie_rows[] = {{288, 0, &movie_tab}, {END, 0, 0}};
static struct fm_menu_row movie_tab_rows[] = {{41, 0, &quality}, {END, 0, 0}};
static struct fm_menu_row quality_tab_rows[] = {
    {40, 0, &film}, {41, 0, &quality}, {42, 0, &grain}, {43, 0, 0}, {44, 0, &sub}, {45, 0, &sub},
    {46, 0, &quality}, {47, 0, &pointer}, {48, 0, &empty}, {END, 0, 0},
};
static struct fm_menu_row setup_tab_rows[] = {{60, 0, 0}, {END, 0, 0}};
static struct fm_menu_row play_tab_rows[] = {{70, 0, 0}, {END, 0, 0}};
static struct fm_menu_row film_rows[] = {{1, 0, 0}, {2, 0, 0}, {9, 0, &acros}, {END, 0, 0}};
/* Key 23 is the inner list's alone: stock answers it for FILM itself while
 * the choice is in use, as it answers ACROS+Ye's key for FILM SIMULATION. */
static struct fm_menu_row acros_rows[] = {{1, 0, 0}, {2, 0, 0}, {23, 0, 0}, {END, 0, 0}};
static struct fm_menu_row quality_rows[] = {{0, 0, 0}, {1, 0, &acros}, {2, 0, 0}, {END, 0, 0}};
static struct fm_menu_row grain_rows[] = {{0, 0, 0}, {1, 0, 0}, {END, 0, 0}};
static struct fm_menu_row sub_rows[] = {{80, 0, 0}, {81, 0, 0}, {END, 0, 0}};
static struct fm_menu_row pointer_rows[] = {{0, 0, 0}, {END, 0, 0}};
static struct fm_menu_row empty_rows[] = {{END, 0, 0}};
/* check_more_pages: SET UP's two pages and a NETWORK/USB SETTING tab. */
static uint64_t more_records[][12] = {RECORD(760, 0, 761, 0), RECORD(760, 0, 762, 0)};
static struct fm_menu_row setup_more_rows[] = {{61, 0, &page_a}, {62, 0, &page_b}, {END, 0, 0}};
static struct fm_menu_row page_a_rows[] = {{90, 0, 0}, {91, 0, 0}, {END, 0, 0}};
static struct fm_menu_row page_b_rows[] = {{92, 0, 0}, {END, 0, 0}};
static struct fm_menu_row movie_more_rows[] = {{288, 0, &movie_tab}, {301, 0, &network_tab}, {END, 0, 0}};
static struct fm_menu_row network_rows[] = {{95, 0, 0}, {96, 0, 0}, {END, 0, 0}};
/* check_grain_page: key 61's page of two settings. */
static struct fm_menu_node roughness, grain_size;
static uint64_t choice_records[][12] = {RECORD(770, 771, 0, 0), RECORD(770, 772, 0, 0), RECORD(770, 773, 0, 0)};
static struct fm_menu_row choice_rows[] = {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {END, 0, 0}};
static struct fm_menu_row grain_page_rows[] = {{90, 0, &roughness}, {91, 0, &grain_size}, {END, 0, 0}};
int check_grain_roughness = 2, check_grain_size;

#define NODE(name, of, parent_node, rows_of, records_of) \
    name = (struct fm_menu_node){.setting = of, .parent = parent_node, .children = rows_of, \
                                 .records = (unsigned char *)records_of}

int film_value = 1, acros_value = 2, quality_value = 1, quality_row = 1, check_movie_menu;
volatile uint32_t check_record_mode;

/* A mod's copy of the still menu, as lib/menu/edit-shadow makes one for a
 * row added in the first tab: the menu and that tab are copies, the second
 * tab is stock's and names stock's menu as its parent. */
static struct fm_menu_node still_copy, quality_tab_copy;
static struct fm_menu_row still_copy_rows[3];
int check_copied;

void check_copy(void)
{
    still_copy = still;
    quality_tab_copy = quality_tab;
    still_copy_rows[0] = still_rows[0];
    still_copy_rows[1] = still_rows[1];
    still_copy_rows[2] = still_rows[2];
    still_copy_rows[0].child = &quality_tab_copy;
    still_copy.children = still_copy_rows;
    quality_tab_copy.parent = &still_copy;
    check_copied = 1;
}

struct fm_menu_node *check_lookup(int number)
{
    /* This body has no movie menu unless a check asks for one, and no menu
     * is asked for by another number. */
    assert(number >= 0 && number <= 2);
    if (number == 1) return check_movie_menu ? &movie : 0;
    return number == 0 ? check_copied ? &still_copy : &still : &playback;
}

int check_availability(int setting, int key)
{
    /* Stock answers 3 for tabs it shows. */
    if (setting == PAGE_SETTING) return key == 44 ? 2 : key == 46 || key == 300 ? 3 : key == 41 ? quality_row : 0;
    if (setting == QUALITY) return key == 2 ? 3 : 0;
    if (setting == FILM) return key == 2 ? 2 : 0;
    return 0;
}

/* Stock's row reader asks the test from its own call site, where a mod may
 * hook the call: the check's hook answers 3 for one setting's one key. */
int check_hook_setting = -1, check_hook_key = -1, check_reader_calls;

static unsigned int count_rows(const struct fm_menu_node *node)
{
    unsigned int count = 0;
    while (node->children && node->children[count].key != END) ++count;
    return count;
}

static int read_row(const struct fm_menu_node *node, unsigned int row, uint32_t *descriptor)
{
    descriptor[0] = (uint32_t)node->children[row].key;
    descriptor[1] = node->setting == check_hook_setting && node->children[row].key == check_hook_key ?
        3u : (uint32_t)check_availability(node->setting, node->children[row].key);
    return 1;
}

/* As stock's reader: the menu itself, its tabs, then their rows' nodes, the
 * first with the setting and more rows than `row`; nothing deeper. */
int check_node_row(int menu, int setting, unsigned int row, uint32_t *descriptor)
{
    const struct fm_menu_node *root = check_lookup(menu);
    unsigned int tab, at;
    ++check_reader_calls;
    if (!root || !descriptor) return 0;
    descriptor[0] = END;
    descriptor[1] = 3;
    descriptor[2] = descriptor[3] = 0;
    if (root->setting == setting && row < count_rows(root)) return read_row(root, row, descriptor);
    for (tab = 0; tab < count_rows(root); ++tab) {
        const struct fm_menu_node *node = root->children[tab].child;
        if (!node) continue;
        if (node->setting == setting && row < count_rows(node)) return read_row(node, row, descriptor);
        for (at = 0; at < count_rows(node); ++at) {
            const struct fm_menu_node *inner = node->children[at].child;
            if (inner && inner->setting == setting && row < count_rows(inner)) return read_row(inner, row, descriptor);
        }
    }
    return 1;
}

int check_value_get(int setting)
{
    if (setting == 0x10e) return check_grain_roughness;
    if (setting == 0x112) return check_grain_size;
    return setting == FILM ? film_value : setting == ACROS ? acros_value : setting == QUALITY ? quality_value : -1;
}

/* Stock's short strings: "+5", a string too long to be a name, one of a
 * character that is not printable, and one that ends past the strings. */
const char check_strings[24] = {'+', '5', 0, 'L', 'O', 'N', 'G', 'N', 'A', 'M', 'E', 0, 1, 0, 0x7f, 0, [23] = '+'};

void check_pointer_label(uintptr_t label) { pointer_records[0][2] = label; }

int check_positions[7], check_stores, check_last_store;
volatile uint16_t check_screen = 9;

int check_position_get(int setting, int index)
{
    assert(setting >= 0xcea && setting <= 0xcf0 && !index);
    return check_positions[setting - 0xcea];
}

int check_position_store(int setting, int value, int index)
{
    assert(setting >= 0xcea && setting <= 0xcf0 && !index);
    check_positions[setting - 0xcea] = value;
    check_last_store = setting;
    return ++check_stores;
}

int check_position_page(int key, int menu)
{
    assert(!menu);
    return key == 61 ? 0xbe : 0x2cf;
}

int check_table[7], check_saves, check_saved_movie = -1;

void check_position_save(int movie)
{
    int at;
    ++check_saves;
    check_saved_movie = movie;
    for (at = 0; at < 7; ++at)
        if (check_table[at] && (at >= 4 || (at >= 2) == (movie != 0)))
            check_position_store(0xcea + at, check_table[at], 0);
}

void check_more_pages(int on)
{
    setup_tab.children = on ? setup_more_rows : setup_tab_rows;
    setup_tab.records = (unsigned char *)(on ? more_records : setup_tab_records);
    movie.children = on ? movie_more_rows : movie_rows;
    movie.records = (unsigned char *)(on ? more_records : movie_records);
}

void check_grain_page(int on)
{
    NODE(roughness, 0x10e, &page_a, choice_rows, choice_records);
    NODE(grain_size, 0x112, &page_a, choice_rows, choice_records);
    page_a.children = on ? grain_page_rows : page_a_rows;
}

int check_iso_auto(int way, int key) { return !way && key == 5; }
int check_iso_auto_key(unsigned int record_mode) { return record_mode == 0x2d ? 0 : 2; }

int tone_absent;

const char *check_tone(int setting)
{
    return tone_absent ? 0 : setting == GRAIN ? "H+1  S-2" : setting == POINTER ? "H 0  S 0" : "?";
}

const char *check_monochromatic(int argument)
{
    (void)argument;
    return "WC +3MG -1";
}

const char *check_monochromatic_movie(int argument)
{
    (void)argument;
    return "WC  0MG  0";
}

void check_tab_rows(int rows) { quality_tab.rows_per_page = rows; }

void check_stock(void)
{
    NODE(still, PAGE_SETTING, 0, still_rows, still_records);
    NODE(playback, PAGE_SETTING, 0, playback_rows, 0);
    NODE(quality_tab, PAGE_SETTING, &still, quality_tab_rows, quality_tab_records);
    NODE(setup_tab, PAGE_SETTING, &still, setup_tab_rows, setup_tab_records);
    NODE(play_tab, PAGE_SETTING, &playback, play_tab_rows, play_tab_records);
    NODE(film, FILM, &quality_tab, film_rows, film_records);
    NODE(acros, ACROS, &film, acros_rows, acros_records);
    NODE(quality, QUALITY, &quality_tab, quality_rows, quality_records);
    NODE(grain, GRAIN, &quality_tab, grain_rows, grain_records);
    NODE(sub, PAGE_SETTING, &quality_tab, sub_rows, sub_records);
    NODE(pointer, POINTER, &quality_tab, pointer_rows, pointer_records);
    NODE(empty, 0, &quality_tab, empty_rows, 0);
    NODE(movie, PAGE_SETTING, 0, movie_rows, movie_records);
    NODE(movie_tab, PAGE_SETTING, &movie, movie_tab_rows, movie_tab_records);
    NODE(page_a, PAGE_SETTING, &setup_tab, page_a_rows, more_records);
    NODE(page_b, PAGE_SETTING, &setup_tab, page_b_rows, more_records);
    NODE(network_tab, PAGE_SETTING, &movie, network_rows, more_records);
    /* The choice of the setting whose value field is an address is named by
     * the address of a string, as a slider's choices are. */
    pointer_records[0][2] = (uintptr_t)check_strings;
    quality_tab.rows_per_page = 8;
    sub.rows_per_page = 1;
}
