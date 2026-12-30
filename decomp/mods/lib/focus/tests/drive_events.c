/* The focus interface builds each drive event's record from what a
 * generation's hooks saw: the 14-byte lens drive request and the completion's
 * position read. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fm_focus_drive_events.h"

static struct FM_FocusDriveSent drive;
static struct FM_FocusPositionRead read;
static int drives, reads;

static void on_drive(const struct FM_FocusDriveSent *event)
{
    drive = *event;
    ++drives;
}
FM_ON(FM_FocusDriveSent, on_drive);

static void on_read(const struct FM_FocusPositionRead *event)
{
    read = *event;
    ++reads;
}
FM_ON(FM_FocusPositionRead, on_read);

static int failures;

static void expect(const char *name, long long got, long long want)
{
    if (got == want) return;
    fprintf(stderr, "%s: got %lld, want %lld\n", name, got, want);
    ++failures;
}

/* Speed at +0, option bytes +2..+5 (positioned at +2), target at +10. */
static void request(uint16_t out[7], uint16_t speed, const uint8_t options[4], int16_t target)
{
    uint8_t *bytes = (uint8_t *)out;
    memset(out, 0xa5, 14);
    out[0] = speed;
    memcpy(bytes + 2, options, 4);
    out[5] = (uint16_t)target;
}

int main(void)
{
    uint16_t words[7];

    request(words, 0x8123, (const uint8_t[]){1, 0x22, 0x33, 0x44}, -1234);
    FM_Focus_driveSent(0, words);
    expect("positioned drive count", drives, 1);
    expect("positioned drive stop", drive.stop, 0);
    expect("positioned drive positioned", drive.positioned, 1);
    expect("positioned drive speed drops bit 15", drive.speed, 0x0123);
    expect("positioned drive target", drive.target, -1234);
    expect("positioned drive options", drive.options, 0x44332201);

    request(words, 0x0400, (const uint8_t[]){0, 0, 0x80, 0}, 2000);
    FM_Focus_driveSent(0, words);
    expect("scan drive positioned", drive.positioned, 0);
    expect("scan drive speed", drive.speed, 0x400);
    expect("scan drive target", drive.target, 2000);
    expect("scan drive options", drive.options, 0x00800000);

    request(words, 0x7fff, (const uint8_t[]){0, 0, 0, 0}, 0);
    FM_Focus_driveSent(1, words);
    expect("stop drive count", drives, 3);
    expect("stop drive stop", drive.stop, 1);
    expect("stop drive positioned", drive.positioned, 1);
    expect("stop drive speed", drive.speed, 0x7fff);

    FM_Focus_positionRead(0x7d1, 1, 0, -42, -0x8000);
    expect("read count", reads, 1);
    expect("read message", read.message, 0x7d1);
    expect("read after result", read.after_result, 1);
    expect("read status", read.status, 0);
    expect("read position", read.position, -42);
    expect("read reply", read.reply, -0x8000);

    FM_Focus_positionRead(0x7d2, 0, 3, 17, 18);
    expect("plain read after result", read.after_result, 0);
    expect("plain read status", read.status, 3);
    expect("plain read position", read.position, 17);

    if (failures) return 1;
    puts("focus drive events: ok");
    return 0;
}
