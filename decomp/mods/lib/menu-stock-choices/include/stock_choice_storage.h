#ifndef XPP_STOCK_CHOICE_STORAGE_H
#define XPP_STOCK_CHOICE_STORAGE_H

struct x70_json_writer;
struct x70_persistent_stock_choice;

/* The "stock_choices" section of FUJIMOD/SETTINGS.JSN as this body stores it.
 * The source its target selects implements these: current/stock_choice_storage.c
 * keeps the current values, and xt20-211/stock_choice_storage.c also keeps the
 * c1..c7 custom-profile snapshots. A body without profile copy deliberately
 * ignores those keys in a card written by one that has them. */

/* Called for each stored current value before the document is published; a
 * nonzero answer rejects the document. */
typedef int stock_choice_storage_check_t(const char *setting, const char *value);

/* 0 published, -22 invalid, or -16 while the settings document parser is
 * busy (the section is then retried). */
int stock_choice_storage_parse(const char *text, int length, stock_choice_storage_check_t *check);
int stock_choice_storage_emit(struct x70_json_writer *writer);
unsigned int stock_choice_storage_count(void);
const char *stock_choice_storage_setting(unsigned int index);
const char *stock_choice_storage_value(unsigned int index);
/* Remember setting's value, replacing its entry or appending one. Returns -1
 * when the card file has no room for another value. */
int stock_choice_storage_remember(const char *setting, const char *value);
void stock_choice_storage_request_save(void);

/* The stable key a stored value names in choice's list. */
unsigned int x70_stock_choice_value_key(const struct x70_persistent_stock_choice *choice, const char *name);

#endif
