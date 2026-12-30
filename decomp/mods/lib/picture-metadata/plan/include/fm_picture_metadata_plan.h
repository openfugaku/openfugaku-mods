#ifndef FM_PICTURE_METADATA_PLAN_H
#define FM_PICTURE_METADATA_PLAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    FM_PICTURE_SHORT = 3,
    FM_PICTURE_LONG = 4,
    FM_PICTURE_MAX_TAGS = 32,
    FM_PICTURE_RAF_GROWTH = 32,
};

typedef struct {
    uint32_t value;
    bool present;
} FM_PictureValue;

typedef struct {
    uint32_t owner;
    uint16_t id;
    uint8_t type;
    uint8_t version;
    FM_PictureValue (*value)(const void *settings);
    bool (*hidden)(void);
} FM_PictureTag;

typedef struct {
    uint16_t id;
    uint8_t type;
    uint32_t value;
} FM_PictureEntry;

typedef struct FM_PictureValues {
    unsigned count;
    FM_PictureEntry entries[FM_PICTURE_MAX_TAGS];
} FM_PictureValues;

typedef struct FM_PictureSource {
    uint32_t revision;
    bool accepted;
    uintptr_t identity;
    FM_PictureValues values;
} FM_PictureSource;

bool FM_PictureMetadata_add(FM_PictureValues *values, const FM_PictureEntry *entry);
FM_PictureValue FM_PictureMetadata_get(const FM_PictureValues *values, uint16_t id);
bool FM_PictureMetadata_latchTag(FM_PictureValues *snapshot, const FM_PictureTag *tag,
                                 const void *settings);
bool FM_PictureMetadata_planTag(FM_PictureValues *plan, const FM_PictureTag *tag,
                                const FM_PictureValues *snapshot);
FM_PictureValue FM_PictureMetadata_decode(const uint8_t *directory, size_t size,
                                          uint16_t id, uint8_t type);

typedef struct {
    uintptr_t identity;
    const void *parse;
    FM_PictureValues values;
} FM_PictureParse;

typedef struct {
    uintptr_t file;
    uint32_t token;
} FM_PictureSelectionKey;

typedef struct {
    FM_PictureSelectionKey key;
    const void *request;
} FM_PictureSelection;

bool FM_PictureMetadata_bindSelection(FM_PictureSelection *selection, FM_PictureSelectionKey key,
                                      const void *request);
bool FM_PictureMetadata_matchesSelection(const FM_PictureSelection *selection, FM_PictureSelectionKey key,
                                         const void *request);
bool FM_PictureMetadata_finishSelection(FM_PictureSelection *selection, FM_PictureSource *source,
                                        FM_PictureParse *parse, FM_PictureSelectionKey key,
                                        const void *request, bool accepted);

typedef struct {
    uint32_t revision;
    const void *request;
} FM_PictureOutputKey;

typedef struct {
    FM_PictureOutputKey pending;
    FM_PictureOutputKey claimed;
} FM_PictureOutputRequests;

bool FM_PictureMetadata_sameOutput(FM_PictureOutputKey lhs, FM_PictureOutputKey rhs);
bool FM_PictureMetadata_claimOutput(FM_PictureOutputRequests *requests, FM_PictureOutputKey key,
                                    uint32_t revision);
void FM_PictureMetadata_invalidatedOutput(FM_PictureOutputRequests *requests, uint32_t revision);

void FM_PictureMetadata_beginSource(FM_PictureParse *transaction, uintptr_t identity, const void *parse);
void FM_PictureMetadata_stageTag(FM_PictureParse *transaction, const void *parse, const FM_PictureTag *tag,
                                 const uint8_t *directory, size_t size);
void FM_PictureMetadata_finishSource(FM_PictureSource *source, FM_PictureParse *transaction,
                                     const void *parse, bool accepted);

#endif
