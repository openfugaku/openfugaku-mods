#ifndef FUJIMOD_ACTIONS_H
#define FUJIMOD_ACTIONS_H

#define ACTION_VALUE_NONE 0xffffffffu

struct fujimod_action;

struct fujimod_action_ops {
    unsigned int (*count)(const struct fujimod_action *);
    unsigned int (*key)(const struct fujimod_action *, unsigned int index);
    unsigned int (*current)(const struct fujimod_action *);
    int (*allowed)(const struct fujimod_action *, unsigned int key);
    void (*apply)(const struct fujimod_action *, unsigned int key);
    void (*caption)(const struct fujimod_action *, unsigned int key,
                    char *out, unsigned int capacity);
    unsigned int (*artwork)(const struct fujimod_action *, unsigned int key);
    const char *(*name)(const struct fujimod_action *, unsigned int key);
    unsigned int (*named)(const struct fujimod_action *, const char *name);
    const char *(*label)(const struct fujimod_action *);
};

/* Providers embed this as their first member. */
struct fujimod_action {
    const struct fujimod_action_ops *ops;
    unsigned char directional;
};

const char *action_label(const struct fujimod_action *);
unsigned int action_count(const struct fujimod_action *);
unsigned int action_key(const struct fujimod_action *, unsigned int index);
int action_index(const struct fujimod_action *, unsigned int key);
int action_allowed(const struct fujimod_action *, unsigned int key);
unsigned int action_named(const struct fujimod_action *, const char *name);
const char *action_name(const struct fujimod_action *, unsigned int key);
int action_apply(const struct fujimod_action *, unsigned int key);
unsigned int action_current(const struct fujimod_action *);
void action_caption(const struct fujimod_action *, unsigned int key,
                    char *out, unsigned int capacity);
unsigned int action_artwork(const struct fujimod_action *, unsigned int key);

#endif
