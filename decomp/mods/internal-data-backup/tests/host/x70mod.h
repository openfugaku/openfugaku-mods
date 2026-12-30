#ifndef INTERNAL_BACKUP_HOST_X70MOD_H
#define INTERNAL_BACKUP_HOST_X70MOD_H

/* Test geometry with a synthetic nonzero base for address-sequence checks. */
#define FM_INTERNAL_STORAGE_BASE 0x12000000u
#define FM_INTERNAL_STORAGE_BYTES (64u * 1024 * 1024)
/* The build passes another prefix to check every 8.3 stem length (XT20, XT2). */
#ifndef FM_INTERNAL_BACKUP_PREFIX
#define FM_INTERNAL_BACKUP_PREFIX "TEST"
#endif

#endif
