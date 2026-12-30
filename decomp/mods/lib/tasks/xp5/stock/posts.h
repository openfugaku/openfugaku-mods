#ifndef FM_TASKS_XP5_POSTS_H
#define FM_TASKS_XP5_POSTS_H

/* The functions that wait for their UI message, in order. The caller
 * serializes put, drop and take. */

#include <stdint.h>
#include "../../include/fm_tasks.h"

#define FM_TASKS_XP5_POSTS 8u

struct FM_TasksXp5Post {
    FM_TaskFunction function;
    void *context;
};

struct FM_TasksXp5Posts {
    struct FM_TasksXp5Post waiting[FM_TASKS_XP5_POSTS];
    uint32_t read, write;
};

/* Add a function. 0, or 1 when FM_TASKS_XP5_POSTS already wait. */
int FM_TasksXp5Posts_put(struct FM_TasksXp5Posts *posts, FM_TaskFunction function, void *context);
/* Take back the function put last, whose message could not be sent. */
void FM_TasksXp5Posts_drop(struct FM_TasksXp5Posts *posts);
/* The function that has waited longest into `post` and 1, or 0 when none
 * waits: a message with no function behind it runs nothing. */
int FM_TasksXp5Posts_take(struct FM_TasksXp5Posts *posts, struct FM_TasksXp5Post *post);

#endif
