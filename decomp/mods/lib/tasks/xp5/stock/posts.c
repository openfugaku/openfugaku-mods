#include "posts.h"

int FM_TasksXp5Posts_put(struct FM_TasksXp5Posts *posts, FM_TaskFunction function, void *context)
{
    if (!function || posts->write - posts->read >= FM_TASKS_XP5_POSTS)
        return 1;
    posts->waiting[posts->write % FM_TASKS_XP5_POSTS] =
        (struct FM_TasksXp5Post){function, context};
    ++posts->write;
    return 0;
}

void FM_TasksXp5Posts_drop(struct FM_TasksXp5Posts *posts)
{
    if (posts->write != posts->read)
        --posts->write;
}

int FM_TasksXp5Posts_take(struct FM_TasksXp5Posts *posts, struct FM_TasksXp5Post *post)
{
    if (posts->write == posts->read)
        return 0;
    *post = posts->waiting[posts->read % FM_TASKS_XP5_POSTS];
    ++posts->read;
    return 1;
}
