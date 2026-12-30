/* The input provider parts of a body whose controls are not bound as raw
 * events yet: the key filter chain's storage and the key poster. No control
 * and no panel are listed (no_touch.c). The generation's own part classifies
 * the codes, delivers the key messages and guards the shared tables. */
#include "../../include/target/fm_input_provider.h"

static struct FM_InputKeyFilterEntry key_filter_entries[FM_INPUT_KEY_FILTER_LIMIT];
static unsigned int key_filter_count;
static struct FM_InputKeyEvent key_filter_events[FM_INPUT_KEY_EVENT_LIMIT];
static FM_InputKeyFilterResultFn key_filter_results[FM_INPUT_KEY_FILTER_LIMIT];
static unsigned int key_filter_result_count;
static const struct FM_InputKeyFilterStore key_filter_store = {
    key_filter_entries, &key_filter_count, key_filter_events,
    key_filter_results, &key_filter_result_count,
};

const struct FM_InputKeyFilterStore *FM_Input_providerKeyFilters(void)
{
    return &key_filter_store;
}

/* Stock's key messages are read where its UI loop receives them; there is no
 * packet reader to replace. */
int FM_Input_providerKeyPacket(FM_InputKeyPacketFn fn)
{
    (void)fn;
    return -1;
}

static volatile FM_InputKeyPoster key_poster;

void FM_Input_providerKeyPoster(FM_InputKeyPoster post) { key_poster = post; }

/* The UI task: a PRESS posts the whole key `control`, stock's code as the
 * filters receive it, so a filter that took a press can give stock the tap it
 * kept. The posted press and release go through the key filters again, so
 * that filter lets them pass. The poster takes codes below the notification
 * line; without a poster nothing is sent. */
void FM_Input_providerSendToStock(const struct FM_InputEvent *event)
{
    FM_InputKeyPoster post = key_poster;
    if (post && event->phase == FM_INPUT_PRESS && event->control < FM_INPUT_KEY_NOTIFICATION_MIN)
        (void)post(event->control);
}

int FM_Input_providerPosition(unsigned int control)
{
    (void)control;
    return -1;
}

void FM_Input_providerHandPosition(unsigned int control, int position)
{
    (void)control;
    (void)position;
}
