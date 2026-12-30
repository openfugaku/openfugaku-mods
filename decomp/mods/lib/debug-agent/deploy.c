#include "deploy.h"

#include <string.h>

#include "fm_debug_platform.h"
#include "x70_checksum.h"

#define READ_ATTEMPTS 3

static uint32_t record_crc(const FM_DeployRecord *record)
{
    return x70_crc32(record, sizeof(*record) - sizeof(record->crc32));
}

/* None, or a slot that holds something. */
static int names_slot(const FM_DeployRecord *record, uint32_t number)
{
    return !number || (number <= 2u && record->slot[number - 1u].bytes);
}

static int record_valid(const FM_DeployRecord *record)
{
    return record->magic == FM_DEPLOY_MAGIC && record->version == FM_DEPLOY_VERSION &&
           record->crc32 == record_crc(record) && names_slot(record, record->committed) &&
           names_slot(record, record->trial) && names_slot(record, record->previous) &&
           names_slot(record, record->original) && (!record->original || record->original != record->trial) &&
           (!record->trial || (record->trial != record->committed && record->trial != record->previous)) &&
           (!record->previous || record->previous != record->committed);
}

static int read_record(const FM_DeployStore *store, int index, FM_DeployRecord *record)
{
    int status = FM_DEBUG_FILE_ERROR;
    for (int attempt = 0; attempt < READ_ATTEMPTS && status == FM_DEBUG_FILE_ERROR; ++attempt)
        status = store->read(store->context, index, record, sizeof(*record));
    return status;
}

void FM_Deploy_load(FM_Deploy *deploy, const FM_DeployStore *store)
{
    FM_DeployRecord records[2];
    int status[2];

    memset(deploy, 0, sizeof(*deploy));
    deploy->store = store;
    for (int i = 0; i < 2; ++i) {
        status[i] = read_record(store, i, &records[i]);
        deploy->valid[i] = status[i] == FM_DEBUG_FILE_OK && record_valid(&records[i]);
    }
    if (status[0] == FM_DEBUG_FILE_MISSING && status[1] == FM_DEBUG_FILE_MISSING) {
        deploy->health = FM_DeployHealth_NONE;
        return;
    }
    if (deploy->valid[0] && deploy->valid[1]) {
        const int32_t ahead = (int32_t)(records[1].sequence - records[0].sequence);
        deploy->current = ahead > 0;
        deploy->health = ahead == 1 || ahead == -1 ? FM_DeployHealth_GOOD : FM_DeployHealth_UNCERTAIN;
    } else {
        deploy->current = deploy->valid[1];
        deploy->health = FM_DeployHealth_UNCERTAIN;
        if (!deploy->valid[deploy->current])
            return;
    }
    deploy->record = records[deploy->current];
}

/* Write `next` over the older file and read it back. The record in memory
 * changes only when that worked. */
static int store_record(FM_Deploy *deploy, FM_DeployRecord *next)
{
    const FM_DeployStore *store = deploy->store;
    const int index = !deploy->current;
    FM_DeployRecord back;

    next->magic = FM_DEPLOY_MAGIC;
    next->version = FM_DEPLOY_VERSION;
    next->sequence = deploy->record.sequence + 1u;
    next->crc32 = record_crc(next);
    if (store->write(store->context, index, next, sizeof(*next)) != FM_DEBUG_FILE_OK ||
        read_record(store, index, &back) != FM_DEBUG_FILE_OK || memcmp(&back, next, sizeof(back)) != 0) {
        /* The older file may now hold anything. The current one is intact. */
        deploy->valid[index] = 0;
        deploy->health = FM_DeployHealth_UNCERTAIN;
        return FM_DEPLOY_STORAGE;
    }
    deploy->record = *next;
    deploy->current = index;
    deploy->valid[index] = 1;
    return FM_DEPLOY_OK;
}

static int good(const FM_Deploy *deploy)
{
    return deploy->health == FM_DeployHealth_GOOD;
}

int FM_Deploy_freeSlot(const FM_Deploy *deploy)
{
    const FM_DeployRecord *record = &deploy->record;
    if (!good(deploy) || record->trial)
        return -1;
    if (!record->committed)
        return record->previous == 1u;
    if (!record->slot[record->committed - 1u].proven)
        return -1;
    return (int)(2u - record->committed);
}

int FM_Deploy_withdraw(FM_Deploy *deploy, int slot)
{
    FM_DeployRecord next = deploy->record;
    if (slot < 0 || slot != FM_Deploy_freeSlot(deploy))
        return FM_DEPLOY_REFUSED;
    memset(&next.slot[slot], 0, sizeof(next.slot[slot]));
    if (next.previous == (uint32_t)slot + 1u)
        next.previous = 0;
    if (next.original == (uint32_t)slot + 1u)
        next.original = 0;
    return store_record(deploy, &next);
}

int FM_Deploy_offer(FM_Deploy *deploy, int slot, uint32_t bytes, const uint8_t sha256[32])
{
    FM_DeployRecord next = deploy->record;
    if (slot < 0 || slot != FM_Deploy_freeSlot(deploy) || next.slot[slot].bytes || !bytes)
        return FM_DEPLOY_REFUSED;
    next.slot[slot].bytes = bytes;
    next.slot[slot].proven = 0;
    memcpy(next.slot[slot].sha256, sha256, 32);
    next.trial = (uint32_t)slot + 1u;
    next.tried = 0;
    ++next.generation;
    return store_record(deploy, &next);
}

static int names_trial(const FM_Deploy *deploy, uint32_t slot, uint32_t generation, const uint8_t sha256[32])
{
    const FM_DeployRecord *record = &deploy->record;
    return good(deploy) && record->trial && record->trial == slot + 1u && record->generation == generation &&
           memcmp(record->slot[record->trial - 1u].sha256, sha256, 32) == 0;
}

int FM_Deploy_try(FM_Deploy *deploy, uint32_t slot, uint32_t generation, const uint8_t sha256[32])
{
    FM_DeployRecord next = deploy->record;
    if (!names_trial(deploy, slot, generation, sha256) || next.tried)
        return FM_DEPLOY_REFUSED;
    next.tried = 1;
    return store_record(deploy, &next);
}

int FM_Deploy_confirm(FM_Deploy *deploy, uint32_t slot, uint32_t generation, const uint8_t sha256[32])
{
    FM_DeployRecord next = deploy->record;
    if (!names_trial(deploy, slot, generation, sha256) || !next.tried)
        return FM_DEPLOY_REFUSED;
    if (next.committed)
        next.previous = next.committed; /* else setup may have left one to go back to */
    next.committed = next.trial;
    next.trial = 0;
    next.tried = 0;
    return store_record(deploy, &next);
}

/* What was never confirmed leaves nothing behind that could be committed later. */
static void forget_trial(FM_DeployRecord *record)
{
    if (record->trial)
        memset(&record->slot[record->trial - 1u], 0, sizeof(record->slot[0]));
    record->trial = 0;
    record->tried = 0;
}

int FM_Deploy_dropTrial(FM_Deploy *deploy, uint32_t generation)
{
    FM_DeployRecord next = deploy->record;
    if (!good(deploy) || !next.trial || next.generation != generation)
        return FM_DEPLOY_REFUSED;
    forget_trial(&next);
    return store_record(deploy, &next);
}

int FM_Deploy_prove(FM_Deploy *deploy)
{
    FM_DeployRecord next = deploy->record;
    if (!good(deploy) || !next.committed || next.slot[next.committed - 1u].proven)
        return FM_DEPLOY_REFUSED;
    next.slot[next.committed - 1u].proven = 1;
    return store_record(deploy, &next);
}

int FM_Deploy_revert(FM_Deploy *deploy)
{
    FM_DeployRecord next = deploy->record;
    const uint32_t back = next.previous;
    if (!good(deploy) || next.trial || (!next.committed && !back))
        return FM_DEPLOY_REFUSED;
    next.previous = next.committed;
    next.committed = back;
    return store_record(deploy, &next);
}

int FM_Deploy_repair(FM_Deploy *deploy, int index)
{
    FM_DeployRecord chosen, other;
    if (deploy->health != FM_DeployHealth_UNCERTAIN || index < 0 || index > 1 || !deploy->valid[index] ||
        read_record(deploy->store, index, &chosen) != FM_DEBUG_FILE_OK || !record_valid(&chosen))
        return FM_DEPLOY_REFUSED;
    /* Number past anything either file could hold, then write the unchosen
     * file first, so the choice exists in one file at every moment. */
    if (read_record(deploy->store, !index, &other) == FM_DEBUG_FILE_OK && record_valid(&other) &&
        (int32_t)(other.sequence - chosen.sequence) > 0)
        deploy->record.sequence = other.sequence;
    else
        deploy->record.sequence = chosen.sequence;
    forget_trial(&chosen);
    deploy->current = index;
    if (store_record(deploy, &chosen) != FM_DEPLOY_OK || store_record(deploy, &chosen) != FM_DEPLOY_OK)
        return FM_DEPLOY_STORAGE;
    deploy->health = FM_DeployHealth_GOOD;
    return FM_DEPLOY_OK;
}
