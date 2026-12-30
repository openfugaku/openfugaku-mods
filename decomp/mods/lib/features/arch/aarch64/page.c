#include "fm_choice_list.h"
#include "fm_features.h"

enum {
    CAPACITY = FM_FEATURE_DECLARATIONS ? FM_FEATURE_DECLARATIONS : 1,
    MAX_LISTS = 3,
    FEATURE_LABEL_CHARS = 27
};

static const uint16_t hide_features[] = u"HIDE FEATURES";
static const uint16_t show[] = u"SHOW";
static const uint16_t hide[] = u"HIDE";
static const uint16_t *const show_hide[2] = {show, hide};

static uint16_t names[CAPACITY][FEATURE_LABEL_CHARS];
static struct fm_choice_row rows[CAPACITY];
FM_CHOICE_LIST_STORAGE(list_storage, CAPACITY, 2 * CAPACITY, MAX_LISTS);

static int set_hidden(unsigned int index, unsigned int value)
{
    return fm_feature_set_hidden_at(index, (int)value);
}

static int make_captions(unsigned int index, const char *name)
{
    uint16_t *destination = names[index];
    unsigned int i;
    for (i = 0; i < FEATURE_LABEL_CHARS - 1 && name[i]; ++i) {
        if ((unsigned char)name[i] >= 0x80)
            return -1;
        destination[i] = (unsigned char)name[i];
    }
    if (name[i])
        return -1;
    destination[i] = 0;
    return 0;
}

int FM_Features_attach(void)
{
    unsigned int count = fm_features_count();
    const unsigned int first = FM_ChoiceList_capacity(count);
    if (!first || count > CAPACITY || count > MAX_LISTS * first)
        return -1;
    for (unsigned int i = 0; i < count; ++i) {
        if (make_captions(i, fm_feature_label_at(i)))
            return -1;
        rows[i] = (struct fm_choice_row){
            .label = names[i],
            .count = 2,
            .options = show_hide,
            .context = i,
            .current = fm_feature_hidden_at,
            .apply = set_hidden,
        };
    }
    if (count == first)
        return FM_ChoiceList_attach(&list_storage, hide_features, rows, count);

    /* The stock setting pool is local to each list. Keep the feature index
     * in the row context so a shared setting never addresses the other list. */
    static const uint16_t *const two[] = {u"HIDE FEATURES 1/2", u"HIDE FEATURES 2/2"};
    static const uint16_t *const three[] = {
        u"HIDE FEATURES 1/3", u"HIDE FEATURES 2/3", u"HIDE FEATURES 3/3",
    };
    const unsigned int lists = (count + first - 1) / first;
    const uint16_t *const *titles = lists == 2 ? two : three;
    struct fm_choice_group groups[MAX_LISTS];
    for (unsigned int i = 0; i < lists; ++i) {
        unsigned int remaining = count - i * first;
        groups[i] = (struct fm_choice_group){
            titles[i], rows + i * first, remaining < first ? remaining : first,
        };
    }
    return FM_ChoiceList_attachGroups(&list_storage, groups, lists);
}
