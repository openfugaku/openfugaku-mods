/* HEALTH.JSN: the generated codec and the store's file operations. */
#include "fm_boot_health_file.h"
#include "x70_ota_store.h"
#include "x70_ota_documents.h"

void FM_BootHealth_parse(const char *text, int length, struct FM_BootHealth *health)
{
    ota_health_t document;
    health->present = 0;
    if (!text || length <= 0 ||
        json_parse_ota_health_with_len(text, (size_t)length, &document) ||
        (document.slot != OTA_HEALTH_SLOT_A && document.slot != OTA_HEALTH_SLOT_B))
        return;
    health->present = 1;
    health->slot = document.slot == OTA_HEALTH_SLOT_B;
    health->gen = document.gen;
    health->open = document.open ? 1 : 0;
    health->unclean = document.unclean;
}

int FM_BootHealth_format(const struct FM_BootHealth *health, char *text, int capacity)
{
    ota_health_t document;
    int length;
    if (!health || !health->present || (health->slot != 0 && health->slot != 1) ||
        health->gen < 0 || health->unclean < 0)
        return X70_OTA_ERROR_FORMAT;
    json_defaults_ota_health(&document);
    document.slot = health->slot ? OTA_HEALTH_SLOT_B : OTA_HEALTH_SLOT_A;
    document.gen = health->gen;
    document.open = health->open != 0;
    document.unclean = health->unclean;
    if (capacity < FM_BOOT_HEALTH_RECORD_SIZE) return X70_OTA_ERROR_SPACE;
    /* The writer adds a NUL, so the document must end before the newline. */
    length = json_write_ota_health(&document, text, FM_BOOT_HEALTH_RECORD_SIZE);
    if (length < 0 || length >= FM_BOOT_HEALTH_RECORD_SIZE) return X70_OTA_ERROR_SPACE;
    while (length < FM_BOOT_HEALTH_RECORD_SIZE - 1) text[length++] = ' ';
    text[length++] = '\n';
    return length;
}

static int append(char *out, int capacity, int *length, const char *text)
{
    while (text && *text) {
        if (*length + 1 >= capacity) return X70_OTA_ERROR_SPACE;
        out[(*length)++] = *text++;
    }
    out[*length] = 0;
    return 0;
}

int FM_BootHealth_path(const struct x70_ota_store *store, char *path, int capacity)
{
    char folder[FM_OTA_FOLDER_SIZE];
    int length = 0;
    if (!store || FM_OTA_firmwareFolder(store->firmware, folder)) return X70_OTA_ERROR_NAME;
    path[0] = 0;
    if (append(path, capacity, &length, store->base) ||
        (length && path[length - 1] != '/' && append(path, capacity, &length, "/")) ||
        append(path, capacity, &length, "FUJIMOD/SYSTEM/") ||
        append(path, capacity, &length, folder) ||
        append(path, capacity, &length, "/HEALTH.JSN"))
        return X70_OTA_ERROR_SPACE;
    return 0;
}

int FM_BootHealth_read(struct x70_ota_store *store, struct FM_BootHealth *health)
{
    char path[X70_OTA_PATH_SIZE], text[FM_BOOT_HEALTH_TEXT_SIZE];
    int length = 0, result;
    if (!health) return X70_OTA_ERROR_IO;
    health->present = 0;
    result = FM_BootHealth_path(store, path, sizeof path);
    if (result) return result;
    result = x70_ota_recover(store, path);
    if (result == X70_OTA_ERROR_MISSING) return 0;
    if (result < 0) return result;
    result = x70_ota_file_read(store, path, text, sizeof text, &length);
    /* Longer than any valid document: torn or foreign, so it counts nothing. */
    if (result == X70_OTA_ERROR_SIZE || result == X70_OTA_ERROR_SPACE ||
        result == X70_OTA_ERROR_MISSING) return 0;
    if (result < 0) return result;
    FM_BootHealth_parse(text, length, health);
    return 0;
}

int FM_BootHealth_write(struct x70_ota_store *store, const struct FM_BootHealth *health)
{
    char path[X70_OTA_PATH_SIZE], text[FM_BOOT_HEALTH_TEXT_SIZE];
    int length, result = FM_BootHealth_path(store, path, sizeof path);
    if (result) return result;
    length = FM_BootHealth_format(health, text, sizeof text);
    if (length < 0) return length;
    return x70_ota_replace_buffer(store, path, text, (unsigned int)length);
}
