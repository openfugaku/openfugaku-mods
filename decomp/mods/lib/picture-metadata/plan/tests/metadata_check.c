#include <assert.h>
#include <string.h>
#include "../raf.h"

static bool hidden;

static bool feature_hidden(void)
{
    return hidden;
}

static FM_PictureValue shot_value(const void *settings)
{
    return (FM_PictureValue){*(const uint32_t *)settings, true};
}

static void output_snapshots(void)
{
    FM_PictureTag tag = {35, 0x1f03, FM_PICTURE_SHORT, 1, shot_value, feature_hidden};
    FM_PictureValues frame_a = {0}, frame_b = {0}, directory_a = {0}, directory_b = {0};
    uint32_t setting = 0;
    assert(FM_PictureMetadata_latchTag(&frame_a, &tag, &setting));
    setting = 8;
    assert(FM_PictureMetadata_latchTag(&frame_b, &tag, &setting));
    assert(FM_PictureMetadata_planTag(&directory_a, &tag, &frame_a));
    hidden = true;
    assert(FM_PictureMetadata_planTag(&directory_b, &tag, &frame_b));
    assert(directory_a.count == 1 && directory_a.entries[0].value == 0);
    assert(!directory_b.count && FM_PictureMetadata_get(&frame_b, tag.id).value == 8);
    hidden = false;
    assert(FM_PictureMetadata_planTag(&directory_b, &tag, &frame_b));
    assert(directory_b.count == 1 && directory_b.entries[0].value == 8);
}

static void maker_values(void)
{
    FM_PictureValues plan = {0};
    FM_PictureEntry short_value = {0x1f03, FM_PICTURE_SHORT, 0};
    FM_PictureEntry long_value = {0x1047, FM_PICTURE_LONG, 0x87654321};
    assert(FM_PictureMetadata_add(&plan, &short_value));
    assert(FM_PictureMetadata_add(&plan, &long_value));
    assert(!FM_PictureMetadata_add(&plan, &short_value));
    assert(plan.count == 2 && plan.entries[0].id == long_value.id);
    short_value.value = 8;
    assert(FM_PictureMetadata_get(&plan, short_value.id).present);
    assert(FM_PictureMetadata_get(&plan, short_value.id).value == 0);
    assert(!FM_PictureMetadata_get(&plan, 0xffff).present);

    uint8_t dir[26] = {1, 0, 3, 0x1f, 3, 0, 1};
    assert(FM_PictureMetadata_decode(dir, 14, 0x1f03, FM_PICTURE_SHORT).present);
    assert(!FM_PictureMetadata_decode(dir, 13, 0x1f03, FM_PICTURE_SHORT).present);
    assert(!FM_PictureMetadata_decode(dir, 14, 0x1f03, FM_PICTURE_LONG).present);
    dir[6] = 2;
    assert(!FM_PictureMetadata_decode(dir, 14, 0x1f03, FM_PICTURE_SHORT).present);
    dir[6] = 1;
    memcpy(dir + 14, dir + 2, 12);
    dir[0] = 2;
    assert(!FM_PictureMetadata_decode(dir, sizeof(dir), 0x1f03, FM_PICTURE_SHORT).present);
    dir[0] = 1;
    dir[4] = 4;
    memcpy(dir + 10, "\x21\x43\x65\x87", 4);
    assert(FM_PictureMetadata_decode(dir, 14, 0x1f03, FM_PICTURE_LONG).value == long_value.value);

    FM_PictureTag tag = {35, 0x1f03, FM_PICTURE_LONG, 1, shot_value, feature_hidden};
    FM_PictureSource selected = {0};
    FM_PictureParse transaction;
    int raf_a = 0, raf_b = 0, thumbnail = 0;
    FM_PictureMetadata_beginSource(&transaction, 71, &raf_a);
    FM_PictureMetadata_stageTag(&transaction, &raf_a, &tag, dir, 14);
    FM_PictureMetadata_finishSource(&selected, &transaction, &raf_a, true);
    assert(selected.accepted && selected.revision == 1 && selected.identity == 71);
    assert(FM_PictureMetadata_get(&selected.values, tag.id).value == long_value.value);

    FM_PictureMetadata_beginSource(&transaction, 72, &raf_b);
    dir[10] = 0;
    FM_PictureMetadata_stageTag(&transaction, &thumbnail, &tag, dir, 14);
    assert(!transaction.values.count);
    FM_PictureMetadata_finishSource(&selected, &transaction, &thumbnail, true);
    assert(selected.revision == 1);
    FM_PictureMetadata_stageTag(&transaction, &raf_b, &tag, dir, 14);
    FM_PictureMetadata_finishSource(&selected, &transaction, &raf_b, false);
    assert(!selected.accepted && selected.revision == 2 && !selected.values.count);

    FM_PictureMetadata_beginSource(&transaction, 73, &raf_b);
    FM_PictureMetadata_finishSource(&selected, &transaction, &raf_b, true);
    assert(selected.accepted && selected.revision == 3 && !selected.values.count);
    FM_PictureMetadata_finishSource(&selected, &transaction, 0, false);
    assert(!selected.accepted && selected.revision == 4 && !selected.identity);
}

static void raf(void)
{
    uint8_t bytes[45] = {0, 0, 0, 1, 1, 0x15, 0, 4, 0, 2, 0, 3};
    uint8_t replacement[] = {0, 9, 0, 16}, data[29] = {1};
    FM_PictureRafEdit edits[] = {{0x117, 28, data, false}, {0x115, 3, replacement, true}};
    uint8_t original[sizeof(bytes)];
    memcpy(original, bytes, sizeof(bytes));
    size_t size = 12;
    assert(!FM_PictureMetadata_editRaf(bytes, &size, sizeof(bytes), edits, 2));
    assert(size == 12 && !memcmp(original, bytes, sizeof(bytes)));
    edits[1].size = sizeof(replacement);
    assert(!FM_PictureMetadata_editRaf(bytes, &size, 43, edits, 2));
    edits[0].size = sizeof(data);
    assert(!FM_PictureMetadata_editRaf(bytes, &size, sizeof(bytes), edits, 2));
    assert(size == 12 && !memcmp(original, bytes, sizeof(bytes)));
    edits[0].size = 28;
    assert(FM_PictureMetadata_editRaf(bytes, &size, 44, edits, 2));
    assert(size == 44 && bytes[3] == 2 && bytes[5] == 0x15 && bytes[13] == 0x17);
    assert(!memcmp(bytes + 8, replacement, sizeof(replacement)));
    assert(FM_PictureMetadata_editRaf(bytes, &size, 44, edits + 1, 1));
    assert(size == 44 && bytes[3] == 2);
}

static void selected_request_identity(void)
{
    const int decode = 0, other_decode = 0;
    const FM_PictureSelectionKey selected = {123, 7};
    const FM_PictureSelectionKey other_file = {456, 7};
    const FM_PictureSelectionKey stale = {123, 6};
    FM_PictureSelection selection = {.key = selected};
    FM_PictureSource source = {.revision = 11, .accepted = true, .identity = 456};
    FM_PictureParse parse = {0};

    assert(!FM_PictureMetadata_bindSelection(&selection, other_file, &decode));
    assert(!FM_PictureMetadata_bindSelection(&selection, stale, &decode));
    assert(!FM_PictureMetadata_finishSelection(&selection, &source, &parse, stale, 0, false));
    assert(source.revision == 11 && source.accepted);
    assert(FM_PictureMetadata_finishSelection(&selection, &source, &parse, selected, 0, false));
    assert(source.revision == 12 && !source.accepted);

    selection.key = selected;
    assert(FM_PictureMetadata_bindSelection(&selection, selected, &decode));
    FM_PictureMetadata_beginSource(&parse, selected.file, &decode);
    assert(!FM_PictureMetadata_finishSelection(&selection, &source, &parse, selected, &other_decode, true));
    assert(!FM_PictureMetadata_finishSelection(&selection, &source, &parse, stale, &decode, true));
    assert(FM_PictureMetadata_finishSelection(&selection, &source, &parse, selected, &decode, true));
    assert(source.revision == 13 && source.accepted && source.identity == selected.file);
    assert(!source.values.count);
    assert(!FM_PictureMetadata_finishSelection(&selection, &source, &parse, selected, &decode, true));
}

static void conversion_request_revisions(void)
{
    const int preview = 0, next_preview = 0;
    const FM_PictureOutputKey first = {4, &preview};
    const FM_PictureOutputKey stale = {3, &preview};
    const FM_PictureOutputKey next = {5, &next_preview};
    FM_PictureOutputRequests requests = {.pending = first};
    assert(!FM_PictureMetadata_claimOutput(&requests, stale, 4));
    assert(!FM_PictureMetadata_claimOutput(&requests, first, 5));
    assert(FM_PictureMetadata_claimOutput(&requests, first, 4));
    requests.pending = (FM_PictureOutputKey){4, &next_preview};
    FM_PictureMetadata_invalidatedOutput(&requests, 5);
    assert(!requests.pending.request && FM_PictureMetadata_sameOutput(requests.claimed, first));
    requests.pending = next;
    assert(!FM_PictureMetadata_claimOutput(&requests, next, 5));
    requests.claimed = (FM_PictureOutputKey){0};
    assert(FM_PictureMetadata_claimOutput(&requests, next, 5));
    assert(!FM_PictureMetadata_sameOutput(requests.claimed, first));
}

int main(void)
{
    output_snapshots();
    maker_values();
    raf();
    selected_request_identity();
    conversion_request_revisions();
    return 0;
}
