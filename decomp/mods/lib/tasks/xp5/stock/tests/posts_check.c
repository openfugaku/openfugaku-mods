/* The X-Processor 5 provider's waiting functions: they come back in the
 * order posted, a full row refuses, and a post whose message was not sent
 * is taken back without disturbing the others. */
#include <assert.h>

#include "../posts.h"

static void one(void *context) { (void)context; }
static void two(void *context) { (void)context; }

int main(void)
{
    struct FM_TasksXp5Posts posts = {0};
    struct FM_TasksXp5Post post;
    unsigned int index;
    int marks[FM_TASKS_XP5_POSTS + 1];

    assert(!FM_TasksXp5Posts_take(&posts, &post));
    assert(FM_TasksXp5Posts_put(&posts, 0, 0) == 1);
    for (index = 0; index < FM_TASKS_XP5_POSTS; ++index)
        assert(FM_TasksXp5Posts_put(&posts, index & 1u ? two : one, &marks[index]) == 0);
    assert(FM_TasksXp5Posts_put(&posts, one, &marks[FM_TASKS_XP5_POSTS]) == 1);
    /* The last one's message was refused. */
    FM_TasksXp5Posts_drop(&posts);
    for (index = 0; index + 1 < FM_TASKS_XP5_POSTS; ++index) {
        assert(FM_TasksXp5Posts_take(&posts, &post));
        assert(post.function == (index & 1u ? two : one) && post.context == &marks[index]);
    }
    assert(!FM_TasksXp5Posts_take(&posts, &post));
    FM_TasksXp5Posts_drop(&posts);
    assert(!FM_TasksXp5Posts_take(&posts, &post));
    /* The row wraps. */
    for (index = 0; index < 3 * FM_TASKS_XP5_POSTS; ++index) {
        assert(FM_TasksXp5Posts_put(&posts, one, &marks[0]) == 0);
        assert(FM_TasksXp5Posts_put(&posts, two, &marks[1]) == 0);
        assert(FM_TasksXp5Posts_take(&posts, &post) && post.function == one);
        assert(FM_TasksXp5Posts_take(&posts, &post) && post.function == two);
    }
    return 0;
}
