/* The stock screen draw of the host test: it draws the parts the test queued, each through the
 * library's part observer as uilib_part_draw would. */
struct uilib_part;
void FM_MenuFooter_partDrawn(const struct uilib_part *part);

static const struct uilib_part *queued[64];
static unsigned int queued_count;

void test_queue(const struct uilib_part *part)
{
    if (queued_count < 64) queued[queued_count++] = part;
}

unsigned int test_stock_screen_draw(unsigned int screen, unsigned int event)
{
    for (unsigned int i = 0; i < queued_count; i++) FM_MenuFooter_partDrawn(queued[i]);
    queued_count = 0;
    return screen + event;
}
