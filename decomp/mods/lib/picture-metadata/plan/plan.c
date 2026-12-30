#include "raf.h"

bool FM_PictureMetadata_add(FM_PictureValues *values, const FM_PictureEntry *entry)
{
    unsigned at = 0;
    if (values->count == FM_PICTURE_MAX_TAGS)
        return false;
    while (at < values->count && values->entries[at].id < entry->id)
        ++at;
    if (at < values->count && values->entries[at].id == entry->id)
        return false;
    for (unsigned i = values->count; i > at; --i)
        values->entries[i] = values->entries[i - 1];
    values->entries[at] = *entry;
    ++values->count;
    return true;
}

FM_PictureValue FM_PictureMetadata_get(const FM_PictureValues *values, uint16_t id)
{
    for (unsigned i = 0; i < values->count; ++i)
        if (values->entries[i].id == id)
            return (FM_PictureValue){values->entries[i].value, true};
    return (FM_PictureValue){0};
}

bool FM_PictureMetadata_latchTag(FM_PictureValues *snapshot, const FM_PictureTag *tag,
                                 const void *settings)
{
    FM_PictureValue value = tag->value(settings);
    FM_PictureEntry entry = {tag->id, tag->type, value.value};
    return !value.present || FM_PictureMetadata_add(snapshot, &entry);
}

bool FM_PictureMetadata_planTag(FM_PictureValues *plan, const FM_PictureTag *tag,
                                const FM_PictureValues *snapshot)
{
    FM_PictureValue value = FM_PictureMetadata_get(snapshot, tag->id);
    FM_PictureEntry entry = {tag->id, tag->type, value.value};
    return !value.present || tag->hidden() || FM_PictureMetadata_add(plan, &entry);
}

static uint16_t le16(const uint8_t *p)
{
    return p[0] | (uint16_t)p[1] << 8;
}

FM_PictureValue FM_PictureMetadata_decode(const uint8_t *directory, size_t size,
                                          uint16_t id, uint8_t type)
{
    FM_PictureValue value = {0};
    if (!directory || size < 2 || (type != FM_PICTURE_SHORT && type != FM_PICTURE_LONG))
        return value;
    unsigned count = le16(directory);
    if (count > (size - 2) / 12 || count > 512)
        return value;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *entry = directory + 2 + 12 * i;
        if (le16(entry) != id)
            continue;
        if (value.present || le16(entry + 2) != type || le16(entry + 4) != 1 ||
            le16(entry + 6) != 0)
            return (FM_PictureValue){0};
        value = (FM_PictureValue){le16(entry + 8), true};
        if (type == FM_PICTURE_LONG)
            value.value |= (uint32_t)le16(entry + 10) << 16;
    }
    return value;
}

void FM_PictureMetadata_beginSource(FM_PictureParse *transaction, uintptr_t identity, const void *parse)
{
    transaction->identity = identity;
    transaction->parse = parse;
    transaction->values.count = 0;
}

void FM_PictureMetadata_stageTag(FM_PictureParse *transaction, const void *parse, const FM_PictureTag *tag,
                                 const uint8_t *directory, size_t size)
{
    if (!parse || transaction->parse != parse)
        return;
    FM_PictureValue value = FM_PictureMetadata_decode(directory, size, tag->id, tag->type);
    if (value.present) {
        FM_PictureEntry entry = {tag->id, tag->type, value.value};
        FM_PictureMetadata_add(&transaction->values, &entry);
    }
}

void FM_PictureMetadata_finishSource(FM_PictureSource *source, FM_PictureParse *transaction,
                                     const void *parse, bool accepted)
{
    if (parse && transaction->parse != parse)
        return;
    ++source->revision;
    source->accepted = parse && accepted;
    source->identity = source->accepted ? transaction->identity : 0;
    if (source->accepted)
        source->values = transaction->values;
    else
        source->values.count = 0;
    transaction->parse = 0;
}

static bool same_selection(FM_PictureSelectionKey lhs, FM_PictureSelectionKey rhs)
{
    return lhs.token && lhs.token == rhs.token && lhs.file && lhs.file == rhs.file;
}

bool FM_PictureMetadata_bindSelection(FM_PictureSelection *selection, FM_PictureSelectionKey key,
                                      const void *request)
{
    if (!same_selection(selection->key, key) || !request ||
        (selection->request && selection->request != request))
        return false;
    selection->request = request;
    return true;
}

bool FM_PictureMetadata_matchesSelection(const FM_PictureSelection *selection, FM_PictureSelectionKey key,
                                         const void *request)
{
    return same_selection(selection->key, key) && request == selection->request;
}

bool FM_PictureMetadata_finishSelection(FM_PictureSelection *selection, FM_PictureSource *source,
                                        FM_PictureParse *parse, FM_PictureSelectionKey key,
                                        const void *request, bool accepted)
{
    if (!FM_PictureMetadata_matchesSelection(selection, key, request) ||
        (accepted && (!request || !parse->parse)))
        return false;
    FM_PictureMetadata_finishSource(source, parse, accepted ? parse->parse : 0, accepted);
    *selection = (FM_PictureSelection){0};
    return true;
}

bool FM_PictureMetadata_sameOutput(FM_PictureOutputKey lhs, FM_PictureOutputKey rhs)
{
    return lhs.request && lhs.request == rhs.request && lhs.revision == rhs.revision;
}

bool FM_PictureMetadata_claimOutput(FM_PictureOutputRequests *requests, FM_PictureOutputKey key,
                                    uint32_t revision)
{
    if (requests->claimed.request || key.revision != revision ||
        !FM_PictureMetadata_sameOutput(requests->pending, key))
        return false;
    requests->claimed = key;
    requests->pending = (FM_PictureOutputKey){0};
    return true;
}

void FM_PictureMetadata_invalidatedOutput(FM_PictureOutputRequests *requests, uint32_t revision)
{
    if (requests->pending.revision != revision)
        requests->pending = (FM_PictureOutputKey){0};
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)p[0] << 8 | p[1];
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = value >> 8;
    p[1] = value;
}

static bool raf_records(const uint8_t *bytes, size_t size, uint32_t *count)
{
    *count = (uint32_t)be16(bytes) << 16 | be16(bytes + 2);
    size_t cursor = 4;
    uint16_t previous = 0;
    for (uint32_t i = 0; i < *count; ++i) {
        if (size - cursor < 4)
            return false;
        uint16_t id = be16(bytes + cursor);
        size_t extent = 4u + be16(bytes + cursor + 2);
        if ((i && id <= previous) || extent > size - cursor)
            return false;
        previous = id;
        cursor += extent;
    }
    return cursor == size;
}

/* Return the existing record or the position where the new record belongs.
 * The entire list has already been checked. */
static size_t raf_position(const uint8_t *bytes, size_t size, uint16_t id)
{
    size_t cursor = 4;
    while (cursor < size && be16(bytes + cursor) < id)
        cursor += 4u + be16(bytes + cursor + 2);
    return cursor;
}

bool FM_PictureMetadata_editRaf(uint8_t *records, size_t *size, size_t capacity,
                                const FM_PictureRafEdit *edits, unsigned count)
{
    uint32_t records_count;
    size_t growth = 0;
    if (*size < 4 || *size > capacity || !raf_records(records, *size, &records_count))
        return false;
    for (unsigned i = 0; i < count; ++i) {
        const FM_PictureRafEdit *edit = &edits[i];
        size_t at = raf_position(records, *size, edit->id);
        bool exists = at < *size && be16(records + at) == edit->id;
        if (exists != edit->replace || !edit->bytes ||
            (exists && be16(records + at + 2) != edit->size))
            return false;
        for (unsigned j = 0; j < i; ++j)
            if (edits[j].id == edit->id)
                return false;
        if (!exists) {
            growth += 4u + edit->size;
            if (growth > FM_PICTURE_RAF_GROWTH || growth > capacity - *size)
                return false;
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        const FM_PictureRafEdit *edit = &edits[i];
        size_t at = raf_position(records, *size, edit->id);
        if (!edit->replace) {
            size_t extent = 4u + edit->size;
            for (size_t end = *size; end > at; --end)
                records[end + extent - 1] = records[end - 1];
            put16(records + at, edit->id);
            put16(records + at + 2, edit->size);
            *size += extent;
            ++records_count;
        }
        for (unsigned offset = 0; offset < edit->size; ++offset)
            records[at + 4 + offset] = edit->bytes[offset];
    }
    put16(records, records_count >> 16);
    put16(records + 2, records_count);
    return true;
}
