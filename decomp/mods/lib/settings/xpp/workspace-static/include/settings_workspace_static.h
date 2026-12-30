/* lib/settings' JSON document workspace: static, in the SD card target's bulk data region (json.c). */
#ifndef SETTINGS_WORKSPACE_H
#define SETTINGS_WORKSPACE_H
#if defined(__APPLE__)   /* host checks have no such section */
#define DOCUMENT_TOKENS_PLACEMENT
#define DOCUMENT_BUFFER_PLACEMENT
#else
#define DOCUMENT_TOKENS_PLACEMENT __attribute__((section(".x70mod.data_region_bulk.json_document_tokens")))
#define DOCUMENT_BUFFER_PLACEMENT __attribute__((section(".x70mod.data_region_bulk.json_document_buffer")))
#endif
#if defined(XPP_TARGET) && !defined(XP4_TARGET) && defined(__arm__)
#define SETTINGS_INTEGER_ONLY_BEGIN _Pragma("GCC push_options") _Pragma("GCC target(\"general-regs-only\")")
#define SETTINGS_INTEGER_ONLY_END _Pragma("GCC pop_options")
#endif
#endif
