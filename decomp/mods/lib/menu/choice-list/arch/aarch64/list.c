#include <stddef.h>
#include <stdint.h>

#include "fm_choice_list.h"
#include "fm_fujimod_page.h"
#include "fm_menu_stock.h"
#include "fm_menu_stock_choices.h"
#include "fm_uilib_text.h"

enum {
    TITLE = 0,
    VERSION,
    FIXED = FM_CHOICE_LIST_FIXED,
    MAX_PAGE_GROUPS = 16,
    /* Lists of one attach call, nested ones included. */
    MAX_NESTED = 32
};

static const uint16_t title[] = u"FUJIMOD";
static const uint16_t version[] = u"FUJIMOD 0.0.1";
static struct fm_menu_row page_rows[1 + MAX_PAGE_GROUPS + 1];
static uint32_t page_records[1 + MAX_PAGE_GROUPS + 1][FM_MENU_RECORD_BYTES / 4];
static unsigned int attached_groups;
/* A row that opens a list has no options: its placeholder choice shows an empty detail, and its key is no setting. */
static struct fm_menu_row link_end[1];
static uint32_t link_record[FM_MENU_RECORD_BYTES / 4];
enum { LINK_KEYS = 32 };

static int add_view(const struct fm_choice_list_storage *storage, unsigned int place, const struct fm_menu_node *list,
                    const struct fm_choice_group *group, unsigned int first)
{
    if (place >= storage->view_capacity || group->count > FM_CHOICE_VIEW_ROWS)
        return -1;
    struct fm_menu_node *view = &storage->views[place].node;
    struct fm_menu_row *rows = storage->views[place].rows;
    *view = *list;
    view->children = rows;
    for (unsigned int i = 0; i <= group->count; ++i)
        rows[i] = list->children[i];
    for (unsigned int i = 0; i < group->count; ++i)
        if (group->rows[i].opens)
            rows[i].child = &storage->choices[first + i].node;
    FM_MenuStock_setListView(list, view);
    return 0;
}

static int link_current(unsigned int context)
{
    (void)context;
    return 0;
}

static int link_apply(unsigned int context, unsigned int index)
{
    (void)context;
    (void)index;
    return 0;
}
static uint32_t page_title_id;

/* A feature row can name a group or a row on a previously attached list.
 * Keep just the two immutable slices of each permanent caption table.
 * Option captions in between can change while the menu is open. */
struct title_table {
    const uint16_t *const *text;
    uint32_t base;
    unsigned int options, rows, end;
};
static struct title_table titles[MAX_PAGE_GROUPS];
static unsigned int title_tables;

static uint32_t published_title(const uint16_t *text)
{
    for (unsigned int table = 0; table < title_tables; ++table) {
        const struct title_table *t = &titles[table];
        for (unsigned int i = FIXED; i < t->end; ++i) {
            if (i >= t->options && i < t->rows)
                continue;
            const uint16_t *other = t->text[i];
            unsigned int j = 0;
            while (text[j] && text[j] == other[j])
                ++j;
            if (text[j] == other[j])
                return t->base + i;
        }
    }
    return 0;
}

static void terminate_record(uint32_t *record)
{
    for (unsigned int word = 0; word < FM_MENU_RECORD_BYTES / 4; ++word)
        record[word] = UINT32_MAX;
}

/* A window too small for every caption keeps only the page's and lists'
 * captions permanent. Rows and options share a pool of IDs that holds two
 * sets of strings: the list's (a label and a value per row position) and the
 * open detail's (one per option position). Records are written once; only the
 * strings change. Stock may redraw the old list or detail after the cursor has
 * left it, and each set is filled only while the cursor is on its own page. */
struct paged_list {
    const struct fm_choice_list_storage *storage;
    unsigned int first, count;
};
static struct paged_list paged_lists[MAX_PAGE_GROUPS];
static unsigned int paged_count;
static uint32_t pool_ids[FM_MENU_MAX_ROWS], detail_title_id;
static unsigned int pool_count;
#define LABEL_ID(position) pool_ids[2 * (position)]
#define VALUE_ID(position) pool_ids[2 * (position) + 1]
static const uint16_t no_text[] = u"";

/* The option records of a row and the index of its first option in the pool. */
static unsigned int option_offset(const struct fm_choice_list_storage *storage, unsigned int row)
{
    const uint32_t (*records)[FM_MENU_RECORD_BYTES / 4] =
        (const void *)storage->choices[row].node.records;
    return (unsigned int)(records - (const uint32_t (*)[FM_MENU_RECORD_BYTES / 4])storage->option_records) - row;
}

static const uint16_t *row_label(const struct fm_choice_list_storage *storage, unsigned int row)
{
    const unsigned int *const row_caption = storage->indexes + storage->groups + storage->option_capacity;
    return storage->captions[row_caption[row]];
}

/* The string of the option a row shows at `position`. */
static const uint16_t *option_text_at(const struct fm_choice_list_storage *storage, unsigned int row,
                                      unsigned int position)
{
    if (position >= storage->choices[row].count)
        return no_text;
    const unsigned int offset = option_offset(storage, row);
    return storage->captions[storage->indexes[storage->groups + offset + storage->labels[offset + position]]];
}

static void present(const struct fm_menu_shadow_choice *choice, bool open)
{
    for (const struct paged_list *list = paged_lists; list < paged_lists + paged_count; ++list) {
        const struct fm_choice_list_storage *storage = list->storage;
        for (unsigned int position = 0; position < list->count; ++position) {
            if (choice != &storage->choices[list->first + position])
                continue;
            if (open) {
                const unsigned int row = list->first + position;
                FM_UilibText_set(FM_UilibTextSet_DETAIL, detail_title_id, row_label(storage, row));
                for (unsigned int i = 0; i < choice->count; ++i)
                    FM_UilibText_set(FM_UilibTextSet_DETAIL, pool_ids[i], option_text_at(storage, row, i));
                return;
            }
            for (unsigned int i = 0; i < list->count; ++i) {
                const unsigned int row = list->first + i;
                const struct fm_menu_shadow_choice *other = &storage->choices[row];
                const int current = other->current(other->context);
                FM_UilibText_set(FM_UilibTextSet_LIST, LABEL_ID(i), row_label(storage, row));
                FM_UilibText_set(FM_UilibTextSet_LIST, VALUE_ID(i),
                                 option_text_at(storage, row, (unsigned int)current));
            }
            return;
        }
    }
}

void FM_ChoiceList_setOptions(const struct fm_choice_list_storage *storage, unsigned int row,
                              const unsigned int *slots, unsigned int count)
{
    struct fm_menu_shadow_choice *choice = &storage->choices[row];
    const unsigned int offset = option_offset(storage, row);
    uint32_t (*records)[FM_MENU_RECORD_BYTES / 4] = storage->option_records + offset + row;
    struct fm_menu_row *rows = storage->option_rows + offset + row;
    if (choice->present) {
        /* labels holds the display order of a paged row. */
        for (unsigned int i = 0; i < count; ++i)
            storage->labels[offset + i] = slots[i];
        if (choice->count == count)
            return;
        for (unsigned int i = choice->count; i < count; ++i) {
            for (unsigned int word = 0; word < FM_MENU_RECORD_BYTES / 4; ++word)
                records[i][word] = 0;
            records[i][0] = records[0][0];
            records[i][2] = records[0][2];
            records[i][4] = pool_ids[i];
            rows[i] = (struct fm_menu_row){.key = (int)i};
        }
        rows[count] = (struct fm_menu_row){.key = FM_MENU_END_KEY};
        terminate_record(records[count]);
        choice->count = count;
        return;
    }
    uint32_t labels[FM_MENU_MAX_ROWS];
    bool changed = choice->count != count;
    for (unsigned int i = 0; i < count; ++i) {
        labels[i] = storage->labels[offset + slots[i]];
        if (records[i][2] != labels[i])
            changed = true;
    }
    if (!changed)
        return;
    choice->count = count;
    FM_MenuShadow_choice(choice, &choice->node, choice->node.parent, choice->node.setting,
                         records[0][0], labels, rows, records);
}

/* The index of a caption in the table: strings with one address share an entry. */
static unsigned int intern(const struct fm_choice_list_storage *storage, const uint16_t *text,
                           unsigned int *texts)
{
    for (unsigned int i = FIXED; i < *texts; ++i)
        if (storage->captions[i] == text)
            return i;
    storage->captions[*texts] = text;
    return (*texts)++;
}

/* Publish what paged lists keep permanent and grow the shared pool, or return
 * -1 before taking any ID. `page` is nonzero when the title and version are
 * still needed. */
static int publish_paged(const struct fm_choice_list_storage *storage, unsigned int groups,
                         unsigned int rows, unsigned int options, int page)
{
    const unsigned int *const group_caption = storage->indexes;
    const unsigned int size = 2 * rows > options ? 2 * rows : options;
    const unsigned int growth = size > pool_count ? size - pool_count : 0;
    unsigned int need = growth + !detail_title_id;
    if (page)
        need += !FM_UilibText_find(storage->captions[TITLE]) + !FM_UilibText_find(storage->captions[VERSION]);
    for (unsigned int group = 0; group < groups; ++group) {
        unsigned int earlier = 0;
        while (group_caption[earlier] != group_caption[group])
            ++earlier;
        if (earlier == group && !FM_UilibText_find(storage->captions[group_caption[group]]))
            ++need;
    }
    if (size > FM_MENU_MAX_ROWS || need > FM_UilibText_available() || FM_MenuStock_prepareChoices())
        return -1;
    if (page && (!FM_UilibText_publish(&storage->captions[TITLE], 1) ||
                 !FM_UilibText_publish(&storage->captions[VERSION], 1)))
        return -1;
    for (unsigned int group = 0; group < groups; ++group) {
        const uint32_t id = FM_UilibText_publish(&storage->captions[group_caption[group]], 1);
        if (!id)
            return -1;
        FM_UilibText_selects(id, FM_UilibTextSet_LIST);
    }
    if (!detail_title_id) {
        detail_title_id = FM_UilibText_reserve(1);
        if (!detail_title_id)
            return -1;
        FM_UilibText_selects(detail_title_id, FM_UilibTextSet_DETAIL);
    }
    if (growth) {
        const uint32_t base = FM_UilibText_reserve(growth);
        if (!base)
            return -1;
        for (unsigned int i = 0; i < growth; ++i)
            pool_ids[pool_count++] = base + i;
    }
    return 0;
}

/* The ID of a permanent caption by its index in the table. A paged list has
 * no table base: its captions were published one by one. */
static uint32_t caption_id(const struct fm_choice_list_storage *storage, uint32_t base,
                           unsigned int index)
{
    return base ? base + index : FM_UilibText_find(storage->captions[index]);
}

unsigned int FM_ChoiceList_capacity(unsigned int limit)
{
    unsigned int rows = 0;
    while (rows < limit && FM_MenuStock_choiceSetting(rows) >= 0)
        ++rows;
    return rows;
}

int FM_ChoiceList_attachGroups(const struct fm_choice_list_storage *storage,
                               const struct fm_choice_group *groups, unsigned int count)
{
    const struct fm_menu_node *layout = FM_MenuStock_choiceLayout();
    unsigned int used = 0;
    unsigned int texts = FIXED, rows = 0, top = 0;
    unsigned int most_rows = 0, most_options = 0;
    if (!layout || !count || count > storage->groups)
        return -1;
    /* The list a group opens from, plus one, or 0 for a list of the FUJIMOD page. */
    unsigned int opener[MAX_NESTED];
    if (count > MAX_NESTED)
        return -1;
    for (unsigned int group = 0; group < count; ++group)
        opener[group] = 0;
    /* Lookup resolves the owning list or detail before matching its ID. */
    for (unsigned int group = 0; group < count; ++group) {
        if (!groups[group].count || groups[group].count > storage->rows - rows ||
            FM_ChoiceList_capacity(groups[group].count) < groups[group].count)
            return -1;
        for (unsigned int i = 0; i < groups[group].count; ++i) {
            const struct fm_choice_row *row = &groups[group].rows[i];
            if (!row->opens)
                continue;
            /* A list opens from one row, and after the list that holds the row. */
            if (row->opens <= group + 1 || row->opens > count || opener[row->opens - 1] ||
                row->count || row->options || row->current || row->apply)
                return -1;
            opener[row->opens - 1] = group + 1;
        }
        rows += groups[group].count;
        if (groups[group].count > most_rows)
            most_rows = groups[group].count;
    }
    for (unsigned int group = 0; group < count; ++group)
        top += !opener[group];
    if (!top || attached_groups + top > MAX_PAGE_GROUPS)
        return -1;
    /* The index of every caption in the text table, in one array: the group
     * captions, then the options of every row, then the row captions. */
    unsigned int *const group_caption = storage->indexes;
    unsigned int *const option_text = group_caption + storage->groups;
    unsigned int *const row_caption = option_text + storage->option_capacity;

    storage->captions[TITLE] = title;
    storage->captions[VERSION] = version;
    /* Group captions lead the table, then the options, so captions shared by
     * several rows (SHOW, HIDE) come before the row captions. */
    for (unsigned int group = 0; group < count; ++group)
        group_caption[group] = intern(storage, groups[group].label, &texts);
    const unsigned int first_option = texts;
    rows = 0;
    for (unsigned int group = 0; group < count; ++group)
        for (unsigned int i = 0; i < groups[group].count; ++i, ++rows) {
            const struct fm_choice_row *row = &groups[group].rows[i];
            if (row->opens)
                continue;
            if (!row->count || row->count > FM_MENU_MAX_ROWS ||
                row->count > storage->option_capacity - used)
                return -1;
            if (row->count > most_options)
                most_options = row->count;
            for (unsigned int option = 0; option < row->count; ++option)
                option_text[used++] = intern(storage, row->options[option], &texts);
        }
    const unsigned int first_row = texts;
    rows = 0;
    for (unsigned int group = 0; group < count; ++group)
        for (unsigned int i = 0; i < groups[group].count; ++i, ++rows) {
            const uint16_t *label = groups[group].rows[i].label;
            row_caption[rows] = published_title(label) ? 0 : intern(storage, label, &texts);
        }

    struct fm_menu_node *page = FM_MenuStock_page();
    const unsigned int skip = page ? FIXED : 0;
    uint32_t text_base = FM_UilibText_publish(storage->captions + skip, texts - skip);
    const bool paged = !text_base;
    if (paged) {
        if (storage->permanent || top != count)
            return -1;
        /* A paged row's label is set from the table, shared title or not. */
        rows = 0;
        for (unsigned int group = 0; group < count; ++group)
            for (unsigned int i = 0; i < groups[group].count; ++i, ++rows)
                row_caption[rows] = intern(storage, groups[group].rows[i].label, &texts);
        if (publish_paged(storage, count, most_rows, most_options, !page))
            return -1;
    } else {
        text_base -= skip;
        if (!page && FM_MenuStock_prepareChoices())
            return -1;
    }
    if (!page) {
        const uint32_t title_id = caption_id(storage, text_base, TITLE);
        if (FM_FujimodPage_attachPublished(title_id, caption_id(storage, text_base, VERSION)))
            return -1;
        page = FM_MenuStock_page();
        if (!page)
            return -1;
        page_title_id = title_id;
        page_rows[0] = page->children[0];
        fm_menu_copy_bytes(page_records[0], page->records, FM_MENU_RECORD_BYTES);
    }

    unsigned int row = 0, at = 0, slot = attached_groups, views = 0;
    used = 0;
    terminate_record(link_record);
    link_end[0] = (struct fm_menu_row){.key = FM_MENU_END_KEY};
    for (unsigned int group = 0; group < count; ++group) {
        struct fm_menu_node *list = &storage->lists[group];
        const uint32_t label = caption_id(storage, text_base, group_caption[group]);
        *list = *page;
        list->parent = opener[group] ? &storage->lists[opener[group] - 1] : page;
        list->children = &storage->list_rows[at];
        list->records = (unsigned char *)storage->list_records[at];
        const unsigned int first = row;
        for (unsigned int i = 0; i < groups[group].count; ++i, ++row) {
            const struct fm_choice_row *description = &groups[group].rows[i];
            const uint32_t caption = paged ? LABEL_ID(i)
                : row_caption[row] ? text_base + row_caption[row]
                                   : published_title(description->label);
            struct fm_menu_shadow_choice *choice = &storage->choices[row];
            choice->present = paged ? present : NULL;
            if (description->opens) {
                /* The row's place in the list's choices stays taken: lookups find a row's choice by position. */
                choice->node = *layout;
                choice->node.parent = list;
                choice->node.setting = FM_MenuStock_choiceSetting(i);
                choice->node.children = link_end;
                choice->node.records = (unsigned char *)link_record;
                choice->count = 0;
                choice->context = 0;
                choice->current = link_current;
                choice->apply = link_apply;
                storage->list_rows[at + i] = (struct fm_menu_row){
                    .key = page_rows[0].key + LINK_KEYS + (int)(description->opens - 1),
                    .child = &storage->lists[description->opens - 1]};
            } else {
                uint32_t *labels = storage->labels + used;
                uint32_t (*records)[FM_MENU_RECORD_BYTES / 4] = storage->option_records + used + row;
                for (unsigned int option = 0; option < description->count; ++option)
                    labels[option] = paged ? pool_ids[option] : text_base + option_text[used + option];
                choice->count = description->count;
                choice->context = description->context;
                choice->current = description->current;
                choice->apply = description->apply;
                if (FM_MenuShadow_choice(choice, layout, list, FM_MenuStock_choiceSetting(i),
                                         paged ? detail_title_id : caption, labels,
                                         storage->option_rows + used + row, records))
                    return -1;
                if (paged)
                    for (unsigned int option = 0; option < description->count; ++option) {
                        records[option][2] = VALUE_ID(i);
                        labels[option] = option;
                    }
                FM_MenuStock_fitChoice(choice);
                used += description->count;
                storage->list_rows[at + i] =
                    (struct fm_menu_row){.key = choice->node.setting, .child = &choice->node};
            }
            storage->list_records[at + i][0] = label;
            storage->list_records[at + i][4] = caption;
        }
        storage->list_rows[at + groups[group].count] = (struct fm_menu_row){.key = FM_MENU_END_KEY};
        terminate_record(storage->list_records[at + groups[group].count]);
        at += groups[group].count + 1;

        if (!opener[group]) {
            ++slot;
            page_rows[slot] =
                (struct fm_menu_row){.key = page_rows[0].key + (int)slot, .child = list};
            for (unsigned int word = 0; word < FM_MENU_RECORD_BYTES / sizeof(uint32_t); ++word)
                page_records[slot][word] = 0;
            page_records[slot][0] = page_title_id;
            page_records[slot][4] = label;
        }
        FM_MenuStock_setChoices(list, &storage->choices[first], groups[group].count);
        for (unsigned int i = 0; i < groups[group].count; ++i)
            if (groups[group].rows[i].opens) {
                if (add_view(storage, views++, list, &groups[group], first))
                    return -1;
                break;
            }
    }
    if (paged) {
        /* Its IDs are not contiguous, so later lists reuse only by pointer. */
        unsigned int first = 0;
        for (unsigned int group = 0; group < count; first += groups[group++].count)
            paged_lists[paged_count++] = (struct paged_list){storage, first, groups[group].count};
    } else {
        titles[title_tables++] = (struct title_table){
            storage->captions, text_base, first_option, first_row, texts
        };
    }
    attached_groups += top;
    page_rows[1 + attached_groups] = (struct fm_menu_row){.key = FM_MENU_END_KEY};
    terminate_record(page_records[1 + attached_groups]);
    page->children = page_rows;
    page->records = (unsigned char *)page_records;
    return 0;
}

int FM_ChoiceList_attach(const struct fm_choice_list_storage *storage, const uint16_t *list_label,
                         const struct fm_choice_row *rows, unsigned int count)
{
    const struct fm_choice_group group = {list_label, rows, count};
    return FM_ChoiceList_attachGroups(storage, &group, 1);
}
