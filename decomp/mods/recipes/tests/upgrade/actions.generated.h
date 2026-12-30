/* The two name types lib/settings/json.c needs; a recipe document has neither. */
#ifndef UPGRADE_CHECK_ACTIONS_H
#define UPGRADE_CHECK_ACTIONS_H
typedef int x70_action_t;
x70_action_t x70_action_from_name(const char *);
const char *x70_action_name(x70_action_t);
#endif
