/* Stock builds the metadata once with the arguments it was given; then every observer sees the completed block, in
 * registration order, and one that registers twice still runs once. */
#include <assert.h>
#include "api.h"
#include "../../../include/x70_record_metadata.h"

void x70_record_metadata_build(struct stage_state *stage, struct capture_metadata *primary, int auxiliary,
                               struct capture_common_metadata *common, struct capture_metadata *vendor,
                               struct capture_tag_payload *tags, int option);

static struct stage_state stage;
static struct capture_metadata primary, vendor;
static struct capture_common_metadata common;
static struct capture_tag_payload tags;
static int built, first_calls, second_calls;

void capture_build_metadata_blocks(struct stage_state *s, struct capture_metadata *p, int auxiliary,
                                   struct capture_common_metadata *c, struct capture_metadata *v,
                                   struct capture_tag_payload *t, int option)
{
    assert(s == &stage && p == &primary && auxiliary == 3 && c == &common && v == &vendor && t == &tags && option == 6);
    assert(!first_calls && !second_calls);
    built++;
    c->words[0] = 5;
}

static void first(const struct x70_record_metadata *event)
{
    assert(built == 1 && event->stage == &stage && event->primary == &primary && event->auxiliary == 3);
    assert(event->common == &common && event->vendor == &vendor && event->tags == &tags && event->option == 6);
    event->common->words[0] *= 4;
    first_calls++;
}

static void second(const struct x70_record_metadata *event)
{
    event->common->words[1] = event->common->words[0] + 7;
    second_calls++;
}

int main(void)
{
    static struct x70_record_metadata_observer a = {.completed = first}, b = {.completed = second}, empty;

    assert(x70_record_metadata_observe(0) == -22);
    assert(x70_record_metadata_observe(&empty) == -22);
    assert(!x70_record_metadata_observe(&a));
    assert(!x70_record_metadata_observe(&a));
    assert(!x70_record_metadata_observe(&b));
    x70_record_metadata_build(&stage, &primary, 3, &common, &vendor, &tags, 6);
    assert(built == 1 && first_calls == 1 && second_calls == 1);
    assert(common.words[0] == 20 && common.words[1] == 27);
    return 0;
}
