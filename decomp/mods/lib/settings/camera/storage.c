/* Where the engine's shared state lives (settings_state.h). Zero-initialized
 * documents keep the builtin names in read-only storage. */
#include "fm_critical_sections.h"
#include "fm_event.h"
#include "../include/target/fm_settings_schedule.h"
#include "../include/target/fm_settings_state.h"
#include <target/fm_settings_text.h>

#ifdef A7_CARD_TARGET
/* Stock's read DMAs into these buffers and its write DMAs out of them, and lib/cardio cleans and
 * invalidates them by cache line around each transfer (x100f-212 CONTRACTS.md violation 3). Whole
 * 64-byte lines (the Cortex-A7's), so no line is shared with a variable the CPU writes during the
 * transfer: its write-back could otherwise land over the SD card's bytes. */
#define DMA_ALIGNED __attribute__((aligned(64)))
#else
#define DMA_ALIGNED
#endif

X70_SHARED struct x70_settings_runtime x70_settings_runtime;
X70_SHARED FM_CriticalLock FM_settingsTicketLock;
X70_SHARED volatile int x70_settings_draining;
FM_SETTINGS_TEXT_BUFFER static char document_text[FM_SETTINGS_DOCUMENT_BYTES] DMA_ALIGNED;
/* X-Processor 5 takes this one from stock's heap while a save is pending (settings.c). */
#if defined(__aarch64__) && !defined(X70_SETTINGS_HOST)
#define SETTINGS_BORROWED_MEMORY
#endif
#ifndef SETTINGS_BORROWED_MEMORY
FM_SETTINGS_OUTPUT_BUFFER char FM_settingsOutput[FM_SETTINGS_DOCUMENT_BYTES] DMA_ALIGNED
#ifdef FM_SETTINGS_NAMED_DOCUMENTS
    __attribute__((aligned(64)))
#endif
    ;
#endif
#ifdef XPP_SETTINGS_BUNDLE
#ifdef XPP_SETTINGS_BUNDLE_HEAP
/* Target switch (x100f-212.h): both buffers are blocks of stock's heap (bundle_heap.c). */
char *bundle_text, *bundle_output;
#else
X70_SHARED_READ char bundle_text[BUNDLE_CAPACITY] DMA_ALIGNED;
X70_SHARED_READ char bundle_output[BUNDLE_OUTPUT] DMA_ALIGNED;
#endif
#endif
X70_SHARED struct document FM_settingsDocuments[DOCUMENTS] = {
    {.text = document_text},
    {0}, /* AF.JSN's text is its owner's (settings.c, register_file) */
#if defined(XPP_SETTINGS_BUNDLE_HEAP)
    {.is_whole = 1},
#elif defined(XPP_SETTINGS_BUNDLE)
    {.whole = bundle_text, .is_whole = 1},
#endif
};
#ifdef XPP_SETTINGS_SLICE
X70_SHARED struct document_slices FM_settingsSlices[DOCUMENTS];
#endif
