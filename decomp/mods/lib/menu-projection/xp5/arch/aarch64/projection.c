#include "fm_xp5_projection.h"
#include "fm_xp5_q_tiles.h"

#include <stddef.h>
#include <stdint.h>

#include "fm_action.h"
#include "fm_action_declare.h"
#include "fm_menu_declarations.h"
#include "fm_menu_kind.h"
#include "fm_menu_stock.h"
#include "fm_menu_stock_choices.h"
#include "fm_mod_menu.h"
#include "fm_choice_list.h"
#include "menu_projection_xp5_target.generated.h"

/* The XP5 projection of declared menus: every VALUE or COMMAND node attached
 * to the FUJIMOD page becomes a row of one list under SHOOTING MENU >
 * FUJIMOD, built from the shared choice editor the way the HIDE FEATURES
 * list is. A choice, toggle or range action with at least two options is a
 * detail with one row per option; a command is a detail with one row, RUN,
 * that runs it. The value is read and applied through the action provider, so
 * a mod declares an action and its place once and the projection owns the
 * stock nodes, records and captions. The build has already ordered the
 * page's children and put the trees attached to it among them. */

/* The rows the build declares on the FUJIMOD page, bounded by one setting ID pool per list. */
#define POOL MENU_PROJECTION_XP5_MENU_PROJECTION_ROWS
#define DECLARED FM_MENU_fujimod_page_rows
/* A detail of this many options or more is shared (see "Shared detail" below). */
#define SHARED_FROM FM_MENU_fujimod_page_shared_from
/* The options of the longest one: whichever row donates the room, every other must fit it. */
#define SHARED_ROOM FM_MENU_fujimod_page_shared_room

extern struct fm_menu_node *volatile menu_cursor;

enum {
    /* The lists of MOD SETTINGS and one list for each page or group, nested ones included. */
    LISTS = FM_MENU_fujimod_page_lists + (FM_MENU_fujimod_page_direct + POOL - 1) / POOL,
    GROUPS = LISTS ? LISTS : 1,
    ROWS = DECLARED ? DECLARED : 1,
    OPTIONS = FM_MENU_fujimod_page_options + FM_MENU_fujimod_page_unbounded * FM_MENU_MAX_ROWS,
    /* A computed row has one option more: the caption its value shows in the list. */
    CAPACITY = OPTIONS + ROWS,
    POOL_TEXTS = OPTIONS && OPTIONS < FM_MENU_MAX_ROWS ? OPTIONS : FM_MENU_MAX_ROWS,
    LABEL_CHARS = 27,
    MAX_LISTS = 9,
    /* In buffers after the captions of their own: the row captions and the
     * values of the list on the screen, by the row's place in it. Two sets
     * of them, so that a list never takes the text IDs of the list the cursor
     * comes from or goes back to: stock draws again only the rows whose
     * IDs changed. */
    SLOT_SETS = 2,
    LABEL_SLOTS = ROWS + CAPACITY + GROUPS,
    VALUE_SLOTS = LABEL_SLOTS + SLOT_SETS * POOL
};

static const uint16_t list_label[] = u"MOD SETTINGS";
static const uint16_t run_label[] = u"RUN";
static const uint16_t blank_label[] = u"";
/* A command's detail has one row, RUN. Its list shows nothing in the value column: the second text, the empty one,
 * is the value of the record, and is not a row. */
static const uint16_t *const run_options[2] = {run_label, blank_label};

static uint16_t buffers[VALUE_SLOTS + SLOT_SETS * POOL][LABEL_CHARS];
/* Stock has few free text IDs. The computed options of every row take the
 * same ones, since only one row's options are on the screen at a time. */
static uint16_t pool[POOL_TEXTS][LABEL_CHARS];
static const uint16_t *option_pointers[CAPACITY];
static FM_ActionId action_ids[ROWS];
static unsigned char commands[ROWS];
static unsigned short own_caption[ROWS]; /* a computed row's value text in buffers, else 0 */
static unsigned char presets[ROWS];
static unsigned short first_option[ROWS]; /* the row's first option in the option arrays */
static unsigned char group_set[GROUPS];   /* the set of slots a list's rows take */
static unsigned char links[ROWS];  /* a row that opens a list of its own */
static unsigned char shared[ROWS]; /* a row whose long detail is the shared one while the row is open */
static struct fm_choice_row rows_[ROWS];
static struct fm_choice_group groups[GROUPS];
FM_CHOICE_LIST_STORAGE_NESTED(list_storage, ROWS, CAPACITY, GROUPS, FM_MENU_fujimod_page_openers);
static unsigned int row_count, group_count, text_count, option_used;

/* Shared detail. A row with a long list of options (a film editor value has 63) would need a record of 96 bytes for
 * each option, and with dozens of such rows the memory is more than a mod may take. Such a row keeps one record, its
 * own value caption, which is all the list shows. One row, the donor, keeps room for the whole list; whichever row the
 * cursor opens takes the donor's rows and records for as long as the cursor is in its detail, and gives them back
 * when the cursor leaves. The options' captions are one set of text ids for them all. */
static int donor_row;                 /* the row that owns the room, or -1 */
static unsigned int open_row;         /* the shared row whose detail is built, or ROWS */
static unsigned char open_from_list;  /* it was built for the highlight of its list, not for the cursor in it */
static uint32_t shared_title[ROWS];   /* the title word of a shared row's records */
/* Set when the captions do not all fit stock's free text IDs. One list is on
 * the screen at a time, so every list then takes the same IDs for its row
 * captions and values, and every row the pool for its options. load() writes
 * the texts of a list when the cursor enters it. */
static int tight;
static unsigned short label_text[ROWS]; /* a row's caption in buffers */
static unsigned int loaded;             /* the group whose texts are in the slots; GROUPS for none */

/* ASCII text as a permanent UTF-16 string. Any other character is not projected. */
static int copy_ascii(uint16_t *destination, const char *utf8)
{
    unsigned int i;
    for (i = 0; i < LABEL_CHARS - 1 && utf8[i]; ++i) {
        if ((unsigned char)utf8[i] >= 0x80)
            return -1;
        destination[i] = (unsigned char)utf8[i];
    }
    if (utf8[i])
        return -1;
    destination[i] = 0;
    return 0;
}

/* A caption that is a text id the provider resolves is not projected. */
static int copy_text(uint16_t *destination, const struct FM_Text *text)
{
    return text->resource ? -1 : copy_ascii(destination, text->utf8);
}

static int same_text(const uint16_t *first, const uint16_t *second)
{
    while (*first && *first == *second) {
        ++first;
        ++second;
    }
    return *first == *second;
}

/* Stock keeps pointers to UTF-16 strings. Share repeated static
 * captions (OFF in particular) but never alias a computed option. */
static const uint16_t *static_option(const uint16_t *text)
{
    for (unsigned int row = 0; row < row_count; ++row) {
        if (commands[row] || own_caption[row])
            continue;
        for (unsigned int i = 0; i < rows_[row].count; ++i) {
            const uint16_t *other = rows_[row].options[i];
            if (same_text(text, other))
                return other;
        }
    }
    return text;
}

/* In the list, every record of a computed row shows the row's own value
 * caption. While the row is open, its records show its options: a preset
 * keeps its published ID when it moves, and the others take the pool. The
 * records are rebuilt when an ID changes, even if the count stayed the same. */
static void refresh_options(unsigned int row, unsigned int count, int current)
{
    if (!own_caption[row] || shared[row] || !count || count >= rows_[row].count)
        return;
    const unsigned int offset = rows_[row].options - option_pointers;
    const uint32_t *published = &list_storage.labels[offset];
    struct fm_menu_shadow_choice *choice = &list_storage.choices[row];
    const int opened = menu_cursor == &choice->node;
    const uint32_t own = published[rows_[row].count - 1];
    uint32_t labels[FM_MENU_MAX_ROWS];
    unsigned int next = presets[row];
    int changed = choice->count != count;
    for (unsigned int i = 0; i < count; ++i) {
        struct FM_ActionOption option;
        uint16_t text[LABEL_CHARS];
        labels[i] = own;
        if (opened || (int)i == current) {
            if (FM_Action_getOption(action_ids[row], (int)i, &option) != FM_Result_DONE ||
                copy_text(text, &option.caption))
                return;
            uint16_t *out = buffers[own_caption[row]];
            if (opened) {
                unsigned int slot = 0;
                while (slot < presets[row] && !same_text(rows_[row].options[slot], text))
                    ++slot;
                out = NULL;
                if (slot == presets[row]) {
                    if (next >= rows_[row].count - 1)
                        return;
                    out = pool[next - presets[row]];
                    slot = next++;
                }
                labels[i] = published[slot];
            }
            for (unsigned int n = 0; out && (out[n] = text[n]) != 0; ++n) {}
        }
        if (list_storage.option_records[offset + row + i][2] != labels[i])
            changed = 1;
    }
    if (!changed)
        return;
    const uint32_t title = list_storage.option_records[offset + row][0];
    choice->count = count;
    FM_MenuShadow_choice(choice, &choice->node, choice->node.parent, choice->node.setting,
                         title, labels, list_storage.option_rows + offset + row,
                         list_storage.option_records + offset + row);
    FM_MenuStock_fitChoice(choice);
}

/* The caption the list shows for the row's value: the caption of its current option. */
static void show_value(unsigned int row, int index)
{
    struct FM_ActionOption option;
    uint16_t text[LABEL_CHARS];
    if (index < 0 || FM_Action_getOption(action_ids[row], index, &option) != FM_Result_DONE ||
        copy_text(text, &option.caption))
        return;
    uint16_t *out = buffers[own_caption[row]];
    for (unsigned int n = 0; (out[n] = text[n]) != 0; ++n) {}
}

/* The detail of a shared row while the cursor is in it: the donor's rows and records, with one record for each
 * option the action lists now, titled as the row is. */
static void open_shared(unsigned int row)
{
    struct FM_Action action;
    struct fm_menu_shadow_choice *choice = &list_storage.choices[row];
    if (donor_row < 0 || open_row == row || FM_Action_get(action_ids[row], &action) != FM_Result_DONE)
        return;
    const unsigned int donor = (unsigned int)donor_row;
    const unsigned int room = rows_[donor].count - 1;
    const unsigned int offset = (unsigned int)(rows_[donor].options - option_pointers);
    unsigned int count = action.count > 0 ? (unsigned int)action.count : 1;
    if (count > room)
        count = room;
    uint32_t labels[FM_MENU_MAX_ROWS];
    for (unsigned int i = 0; i < count; ++i) {
        struct FM_ActionOption option;
        labels[i] = list_storage.labels[offset + i];
        if (FM_Action_getOption(action_ids[row], (int)i, &option) != FM_Result_DONE ||
            copy_text(pool[i], &option.caption))
            pool[i][0] = 0;
    }
    choice->count = count;
    FM_MenuShadow_choice(choice, &choice->node, choice->node.parent, choice->node.setting, shared_title[row],
                         labels, list_storage.option_rows + offset + donor,
                         list_storage.option_records + offset + donor);
    FM_MenuStock_fitChoice(choice);
    open_row = row;
}

/* A shared row in the list: one record, the caption of its value. */
static void build_closed(unsigned int row)
{
    struct fm_menu_shadow_choice *choice = &list_storage.choices[row];
    const unsigned int offset = (unsigned int)(rows_[row].options - option_pointers);
    uint32_t own = list_storage.labels[offset + rows_[row].count - 1];
    choice->count = 1;
    FM_MenuShadow_choice(choice, &choice->node, choice->node.parent, choice->node.setting, shared_title[row],
                         &own, list_storage.option_rows + offset + row,
                         list_storage.option_records + offset + row);
    FM_MenuStock_fitChoice(choice);
}

/* Give the donor's room back: the row keeps only its value caption, and so does the donor, whose room the row used. */
static void close_shared(unsigned int row)
{
    build_closed(row);
    if (donor_row >= 0 && row != (unsigned int)donor_row)
        build_closed((unsigned int)donor_row);
    if (open_row == row)
        open_row = ROWS;
}

/* The first row of the list that holds `row`, and the list's place, or GROUPS. */
static unsigned int group_holding(unsigned int row, unsigned int *first)
{
    for (unsigned int group = 0, at = 0; group < group_count; at += groups[group++].count)
        if (row >= at && row < at + groups[group].count) {
            *first = at;
            return group;
        }
    return GROUPS;
}

/* The cursor is on the list that holds the row, and the row is the highlighted one. */
static int highlighted(unsigned int row, const struct fm_menu_node *node)
{
    unsigned int first, group = group_holding(row, &first);
    return group != GROUPS && node == &list_storage.lists[group] && FM_MenuStock_choiceCursorRow() == row - first;
}

static int current_option(unsigned int row)
{
    struct FM_Action action;
    int index;
    if (row >= ROWS || commands[row] || links[row] ||
        FM_Action_get(action_ids[row], &action) != FM_Result_DONE)
        return 0;
    index = FM_Action_optionIndex(action_ids[row], action.current);
    if (shared[row]) {
        show_value(row, index);
        /* Stock asks for the current option of the row it is about to enter while the cursor is still on the list,
         * before the cursor hook runs: the detail of the highlighted row is built then, so that it opens on this
         * option. The cursor in the detail wants it too. */
        if (menu_cursor == &list_storage.choices[row].node || highlighted(row, menu_cursor)) {
            if (open_row != row) {
                if (open_row < ROWS)
                    close_shared(open_row);
                open_shared(row);
                open_from_list = menu_cursor != &list_storage.choices[row].node;
            }
        } else if (open_row == row) {
            close_shared(row);
        }
        return open_row == row && index > 0 ? index : 0;
    }
    refresh_options(row, action.count, index);
    return index < 0 ? 0 : index;
}

static int apply_option(unsigned int row, unsigned int index)
{
    struct FM_ActionOption option;
    if (row >= ROWS || links[row])
        return 0;
    if (commands[row])
        return FM_Action_apply(action_ids[row], FM_ACTION_NONE) == FM_Result_DONE;
    if (FM_Action_getOption(action_ids[row], (int)index, &option) != FM_Result_DONE)
        return 0;
    if (FM_Action_apply(action_ids[row], option.key) != FM_Result_DONE)
        return 0;
    /* The value's caption now; a shared detail stays as it is until the cursor leaves it. */
    if (own_caption[row])
        (void)current_option(row);
    return 1;
}

/* Whether a row can be projected, and how many options its detail lists. */
static int option_count(const struct FM_Action *action)
{
    switch (action->kind) {
    case FM_ActionKind_COMMAND:
        return action->count == 0 ? 1 : -1;
    case FM_ActionKind_CHOICE:
    case FM_ActionKind_TOGGLE:
    case FM_ActionKind_RANGE:
        return action->count >= 1 && action->count <= FM_MENU_MAX_ROWS ? action->count : -1;
    }
    return -1;
}

/* Append the row a VALUE or COMMAND node declares. Returns 1 when it was added,
 * 0 when it is not projected (the list has no setting ID left, or the action
 * is not a kind a row can show) and -1 when its captions do not fit. */
static int add_row(const struct FM_ModMenuNode *node, unsigned int first, unsigned int set)
{
    struct FM_Action action;
    FM_ActionId id = node->ref;
    int count;
    if ((node->kind != FM_MenuKind_VALUE && node->kind != FM_MenuKind_COMMAND) ||
        row_count >= ROWS || row_count - first >= FM_ChoiceList_capacity(POOL) ||
        FM_Action_get(id, &action) != FM_Result_DONE || (count = option_count(&action)) < 0)
        return 0;
    const unsigned int number = FM_Id_number(id) - FM_ID_MOD_FIRST;
    const struct FM_ActionDecl *decl = number < FM_modActionCount ? FM_modActions[number] : NULL;
    if (decl && decl->count && decl->option_limit > count)
        count = decl->option_limit;
    if (action.kind == FM_ActionKind_COMMAND)
        count = 2; /* RUN, and the empty text of its value */
    int computed = decl && decl->count && action.kind != FM_ActionKind_COMMAND;
    /* A long detail is shared: the donor, the first such row, keeps room for the options, every other row only for its
     * value caption. */
    const int is_shared = computed && decl->option_limit >= (int)SHARED_FROM;
    const int donates = is_shared && donor_row < 0;
    if (is_shared)
        count = donates ? SHARED_ROOM : 0;
    const int preset = computed && decl->preset_caption && !tight && !is_shared;
    if (tight && action.kind != FM_ActionKind_COMMAND && count < FM_MENU_MAX_ROWS)
        computed = 1;
    if (count + computed > FM_MENU_MAX_ROWS ||
        (unsigned int)(count + computed) > CAPACITY - option_used)
        return -1;
    const unsigned int row = row_count;
    own_caption[row] = presets[row] = links[row] = shared[row] = 0;
    first_option[row] = (unsigned short)option_used;
    shared[row] = (unsigned char)is_shared;
    if (donates)
        donor_row = (int)row;
    action_ids[row] = id;
    commands[row] = action.kind == FM_ActionKind_COMMAND;
    if (copy_text(buffers[text_count], &action.label))
        return -1;
    label_text[row] = text_count++;
    rows_[row] = (struct fm_choice_row){.label = buffers[tight ? LABEL_SLOTS + set * POOL + row - first : label_text[row]], .count = (unsigned int)count,
                                        .context = row, .current = current_option,
                                        .apply = apply_option};
    if (commands[row]) {
        rows_[row].options = run_options;
    } else {
        if (preset) {
            while (presets[row] < count) {
                struct FM_Text caption = {0};
                if (!decl->preset_caption(presets[row], &caption))
                    break;
                if (copy_text(buffers[text_count], &caption))
                    return -1;
                option_pointers[option_used + presets[row]++] = static_option(buffers[text_count++]);
            }
        }
        for (int option = presets[row]; option < count; ++option) {
            struct FM_ActionOption description;
            if (computed) {
                option_pointers[option_used + option] = pool[option - presets[row]];
                continue;
            }
            if (option < action.count &&
                (FM_Action_getOption(id, option, &description) != FM_Result_DONE ||
                 copy_text(buffers[text_count], &description.caption)))
                return -1;
            option_pointers[option_used + option] = static_option(buffers[text_count++]);
        }
        if (computed) {
            own_caption[row] = tight ? VALUE_SLOTS + set * POOL + row - first : text_count++;
            option_pointers[option_used + count++] = buffers[own_caption[row]];
            rows_[row].count = count;
        }
        rows_[row].options = &option_pointers[option_used];
    }
    option_used += count;
    ++row_count;
    return 1;
}

/* The row that opens a list of its own, with the list's title for its caption. Returns 1, or -1 when it does not fit. */
static int add_link(const struct FM_ModMenuNode *node, uint16_t *label, unsigned int label_index, unsigned int first)
{
    if (row_count >= ROWS || row_count - first >= FM_ChoiceList_capacity(POOL) || copy_ascii(label, node->label))
        return -1;
    const unsigned int row = row_count;
    own_caption[row] = presets[row] = shared[row] = commands[row] = 0;
    first_option[row] = (unsigned short)option_used;
    links[row] = 1;
    action_ids[row] = FM_ACTION_NONE;
    label_text[row] = label_index;
    rows_[row] = (struct fm_choice_row){.label = label};
    ++row_count;
    return 1;
}

static int is_list(const struct FM_ModMenuNode *node)
{
    return (node->kind == FM_MenuKind_PAGE || node->kind == FM_MenuKind_GROUP) && node->label;
}

/* Whether a page inside a page has anything stock's menu can list: a row it can show, or a page that has one. A page
 * of readouts (INFO) has nothing. A page with rows computed while the camera runs (ROWS) is left out whole: the list
 * would show what is beside the rows, such as ADD, without the rows it is about. */
static int has_rows(const struct FM_ModMenuNode *list)
{
    const struct FM_ModMenuNode *members = &FM_modMenuNodes[list->first_child - FM_ID_MOD_FIRST];
    for (unsigned int member = 0; member < list->child_count; ++member)
        if (members[member].kind == FM_MOD_MENU_ROWS)
            return 0;
    for (unsigned int member = 0; member < list->child_count; ++member) {
        struct FM_Action action;
        if (is_list(&members[member])) {
            if (has_rows(&members[member]))
                return 1;
        } else if ((members[member].kind == FM_MenuKind_VALUE || members[member].kind == FM_MenuKind_COMMAND) &&
                   FM_Action_get(members[member].ref, &action) == FM_Result_DONE && option_count(&action) >= 0) {
            return 1;
        }
    }
    return 0;
}

/* A list for a PAGE or GROUP: its rows, then the lists of the pages in it, each opened from its row. A page inside a
 * page is a list nested in the list of the page it is in, so a list the page of a mod holds never becomes a row of the
 * FUJIMOD page. `label` is the list's caption, also the caption of the row that opens it. Returns 1 when the list was
 * added, 0 when it projects no row, -1 when something did not fit. */
static int add_group(const struct FM_ModMenuNode *group, uint16_t *label, unsigned int depth)
{
    const unsigned int nested = depth != 0;
    if (group_count >= GROUPS)
        return nested ? -1 : 0;
    /* The cursor goes from a list to the list it opens or back: depth by depth the sets alternate. */
    const unsigned int index = group_count++, first = row_count, set = depth % SLOT_SETS;
    group_set[index] = (unsigned char)set;
    const struct FM_ModMenuNode *members = &FM_modMenuNodes[group->first_child - FM_ID_MOD_FIRST];
    struct { unsigned int row, label_index; } opens[POOL];
    unsigned int pages = 0;
    for (unsigned int member = 0; member < group->child_count; ++member) {
        if (is_list(&members[member])) {
            if (!has_rows(&members[member]))
                continue;
            /* A page the list has no room for row for is not projected. */
            if (pages >= POOL || text_count >= LABEL_SLOTS)
                return -1;
            const unsigned int label_index = text_count++;
            opens[pages].row = row_count;
            opens[pages].label_index = label_index;
            if (add_link(&members[member], buffers[label_index], label_index, first) < 0)
                return -1;
            ++pages;
        } else if (add_row(&members[member], first, set) < 0) {
            return -1;
        }
    }
    if (row_count == first) {
        --group_count;
        return nested ? -1 : 0;
    }
    groups[index] = (struct fm_choice_group){label, &rows_[first], row_count - first};
    for (unsigned int page = 0, member = 0; page < pages; ++page) {
        while (!is_list(&members[member]) || !has_rows(&members[member]))
            ++member;
        rows_[opens[page].row].opens = group_count + 1;
        if (add_group(&members[member++], buffers[opens[page].label_index], depth + 1) < 0)
            return -1;
    }
    return 1;
}

/* The page's rows go into lists: its direct VALUE and COMMAND children into
 * MOD SETTINGS, and each PAGE or GROUP child into a list of its own, labelled
 * with its title; a PAGE or GROUP inside one of those into a list opened from
 * a row of its list. MOD SETTINGS comes first. A group that projects no row is left out. */
static int project(void)
{
    /* Empty slots match no caption another list publishes. */
    for (unsigned int slot = 0; slot < SLOT_SETS * POOL; ++slot)
        buffers[LABEL_SLOTS + slot][0] = 0;
    loaded = GROUPS;
    row_count = group_count = text_count = option_used = 0;
    donor_row = -1;
    open_row = ROWS;
    open_from_list = 0;
    const struct FM_ModMenuNode *page_node = &FM_modMenuNodes[FM_MENU_fujimod_page - FM_ID_MOD_FIRST];
    const struct FM_ModMenuNode *children = &FM_modMenuNodes[page_node->first_child - FM_ID_MOD_FIRST];

    /* Direct actions fill as many lists as they need, one setting pool each.
     * Each named page gets its own pool. */
    const unsigned int capacity = FM_ChoiceList_capacity(POOL);
    if (!capacity)
        return -1;
    for (unsigned int child = 0; child < page_node->child_count; ++child) {
        const int added = add_row(&children[child], row_count - row_count % capacity, 0);
        if (added < 0)
            return -1;
    }
    const unsigned int lists = (row_count + capacity - 1) / capacity, direct = row_count;
    if (lists > MAX_LISTS || lists > GROUPS)
        return -1;
    for (unsigned int list = 0; list < lists; ++list) {
        const uint16_t *label = list_label;
        if (lists > 1) {
            uint16_t *text = buffers[text_count++];
            unsigned int n = 0;
            for (; list_label[n]; ++n)
                text[n] = list_label[n];
            text[n++] = u' ';
            text[n++] = (uint16_t)(u'1' + list);
            text[n++] = u'/';
            text[n++] = (uint16_t)(u'0' + lists);
            text[n] = 0;
            label = text;
        }
        const unsigned int first = list * capacity;
        group_set[group_count] = 0;
        groups[group_count++] = (struct fm_choice_group){
            label, &rows_[first], direct - first < capacity ? direct - first : capacity};
    }

    for (unsigned int child = 0; child < page_node->child_count && group_count < GROUPS; ++child) {
        if (!is_list(&children[child]))
            continue;
        if (text_count >= LABEL_SLOTS)
            return -1;
        uint16_t *label = buffers[text_count++];
        if (copy_ascii(label, children[child].label) || add_group(&children[child], label, 0) < 0)
            return -1;
    }
    if (!group_count || FM_ChoiceList_attachGroups(&list_storage, groups, group_count))
        return -1;
    for (unsigned int row = 0; row < row_count; ++row) {
        if (!commands[row])
            continue;
        /* One row, RUN, in a detail whose value is the empty text. */
        struct fm_menu_shadow_choice *choice = &list_storage.choices[row];
        const uint32_t title = list_storage.option_records[first_option[row] + row][0];
        const uint32_t texts[2] = {list_storage.labels[first_option[row]], list_storage.labels[first_option[row] + 1]};
        choice->count = 1;
        FM_MenuShadow_choice(choice, &choice->node, choice->node.parent, choice->node.setting, title, texts,
                             list_storage.option_rows + first_option[row] + row,
                             list_storage.option_records + first_option[row] + row);
        FM_MenuStock_fitChoice(choice);
        list_storage.option_records[first_option[row] + row][2] = texts[1];
    }
    for (unsigned int row = 0; row < row_count; ++row) {
        if (!shared[row])
            continue;
        /* The records the choice editor built hold the title of the row's detail. */
        const unsigned int offset = (unsigned int)(rows_[row].options - option_pointers);
        shared_title[row] = list_storage.option_records[offset + row][0];
        close_shared(row);
    }
    for (unsigned int row = 0; row < row_count; ++row)
        if (own_caption[row])
            (void)current_option(row);
    if (FM_Projection_attachQTiles && FM_Projection_attachQTiles())
        return -1;
    return 0;
}

/* The group whose list or row `node` is, or GROUPS. */
static unsigned int group_of(const struct fm_menu_node *node)
{
    for (unsigned int group = 0, first = 0; group < group_count; first += groups[group++].count) {
        if (node == &list_storage.lists[group])
            return group;
        for (unsigned int i = 0; i < groups[group].count; ++i)
            if (node == &list_storage.choices[first + i].node)
                return group;
    }
    return GROUPS;
}

static void load(const struct fm_menu_node *node)
{
    if (!tight)
        return;
    const unsigned int group = group_of(node);
    if (group == GROUPS || group == loaded)
        return;
    loaded = group;
    const unsigned int first = groups[group].rows - rows_;
    for (unsigned int i = 0; i < groups[group].count; ++i) {
        if (links[first + i])
            continue;
        const uint16_t *text = buffers[label_text[first + i]];
        uint16_t *slot = buffers[LABEL_SLOTS + group_set[group] * POOL + i];
        for (unsigned int n = 0; (slot[n] = text[n]) != 0; ++n) {}
        (void)current_option(first + i);
    }
}

/* The cursor moves: the detail of a shared row is built for the row it enters, and given back by the row it leaves. */
static void follow_shared(const struct fm_menu_node *node)
{
    if (donor_row < 0)
        return;
    if (open_row < ROWS) {
        if (node == &list_storage.choices[open_row].node) {
            open_from_list = 0;
            return;
        }
        if (!open_from_list || !highlighted(open_row, node))
            close_shared(open_row);
    }
    if (open_row < ROWS)
        return;
    for (unsigned int row = 0; row < row_count; ++row)
        if (shared[row] && node == &list_storage.choices[row].node) {
            open_shared(row);
            open_from_list = 0;
            return;
        }
}

static struct fm_menu_node *cursor_enters(struct fm_menu_node *node)
{
    follow_shared(node);
    load(node);
    return node;
}

/* A lookup before the cursor moved again, as when the menu reopens on a list. */
static struct fm_menu_node *lookup_from(struct fm_menu_node *node, const struct fm_menu_node *active)
{
    follow_shared(active);
    load(active);
    return node;
}

static const struct FM_MenuStockExtension texts_follow_cursor = {.cursor = cursor_enters, .map = lookup_from};

/* The menu registry calls this again on every lookup until it succeeds (a
 * text table that is not ready yet, for one), so each call starts the
 * tables over. */
static int follow(void)
{
    static int following;
    if (!following && !FM_MenuStock_extend(&texts_follow_cursor))
        return -1;
    following = 1;
    return 0;
}

int FM_Projection_attach(void)
{
    tight = 0;
    if (!project())
        /* A shared detail follows the cursor, whatever the captions need. */
        return donor_row >= 0 ? follow() : 0;
    tight = 1;
    if (project())
        return -1;
    return follow();
}
