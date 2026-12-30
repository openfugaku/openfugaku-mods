/* The stock functions the provider calls, played by stock.c. */
#pragma once
#include <stdint.h>

int32_t volume_info_get(uint32_t volume, uint32_t query, void *answer);
uint32_t volume_base_path_get(uint32_t volume, const char *prefix, char *path);
void dcf_folder_suffix_set(const char *characters);
void *recf_save_entry_get(void *picture, uint32_t volume, uint32_t type, uint32_t format, int32_t *entry);
uint32_t volume_remaining_files_after_reserve(uint32_t volume, uint32_t reserve);
