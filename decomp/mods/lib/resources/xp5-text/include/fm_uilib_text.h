#ifndef FM_UILIB_TEXT_H
#define FM_UILIB_TEXT_H

#include <stddef.h>
#include <stdint.h>

/* Publish a contiguous run of captions from the menu task. The strings
 * must remain valid for the life of the image. Repeating the same run
 * reuses its IDs. Returns zero if the overlay or space is unavailable. */
unsigned int FM_UilibText_publish(const uint16_t *const *text, size_t count);

/* For a window too small to hold every caption permanently. Each reserved ID
 * holds one string in a list set and one in a detail set, both empty at first.
 * Stock re-reads text on every draw, title first, so reading a title chooses
 * the set the rest of the draw sees. Reserved IDs are never returned by
 * publish or find. */
enum FM_UilibTextSet { FM_UilibTextSet_LIST, FM_UilibTextSet_DETAIL };
unsigned int FM_UilibText_reserve(size_t count); /* first of count contiguous IDs, or zero */
void FM_UilibText_set(enum FM_UilibTextSet set, unsigned int id, const uint16_t *text);
/* Reading id, permanent or reserved, chooses set. */
void FM_UilibText_selects(unsigned int id, enum FM_UilibTextSet set);
/* The UTF-16 getter for an ID this provider has handed out. */
const uint16_t *FM_UilibText_get(uint64_t id, unsigned int line);
/* The permanent ID already showing exactly this string pointer, or zero. */
unsigned int FM_UilibText_find(const uint16_t *text);
/* IDs still free; zero until the overlay is ready. */
unsigned int FM_UilibText_available(void);

#endif
