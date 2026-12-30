/* The on-screen message of the installer: a dark band centered on the frame with one or two lines
 * of text, drawn as a foreground screen overlay while a flash write is pending, running or just
 * finished (sd_autostart.c sets SdAutostart_phase). The text is a 5x7 pixel font drawn with
 * rectangle fills, scaled to the frame: the rear screen is 720x480 (X-T3) or 900x600 (X-T4) and the
 * viewfinder 1280x960, and the two lines fit all three. One font pixel is 2 frame pixels on a 720 wide
 * screen and 3 on a 900 wide one, so the text is the same size on both 3-inch screens or larger. */
#include "x70mod.h"
#include "x70_osd_image.h"
#include "sd_autostart.h"

#define CELL_W 6
#define CELL_H 7
#define LINE_GAP 3
#define PAD 2
#define TEXT_COLOR 0xffffffffu
#define BAND_COLOR 0xff000000u
/* "DO NOT TURN OFF THE CAMERA", the longest line. */
#define BAND_COLUMNS 26

/* One glyph: seven rows of five pixels, the leftmost in bit 4. */
struct SdAutostart_glyph { char ch; unsigned char rows[CELL_H]; };

static const struct SdAutostart_glyph glyphs[] = {
    {'A', {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}}, {'B', {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}}, {'P', {0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10}},
    {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}}, {'C', {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e}},
    {'D', {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e}}, {'E', {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}},
    {'F', {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10}}, {'G', {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0f}},
    {'H', {0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}}, {'I', {0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e}},
    {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f}}, {'M', {0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}}, {'O', {0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}},
    {'R', {0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11}}, {'S', {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e}},
    {'T', {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}}, {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}},
    {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04}}, {'Y', {0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04}},
    {'-', {0x00, 0x00, 0x00, 0x1f, 0x00, 0x00, 0x00}},
    {'0', {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e}}, {'1', {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e}},
    {'2', {0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f}}, {'3', {0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e}},
    {'4', {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}}, {'5', {0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e}},
    {'6', {0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e}}, {'7', {0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}}, {'9', {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c}},
};

static char first[32], second[32];
X70_SHARED volatile int SdAutostart_drawnPhase;

static char *put(char *at, const char *text)
{
    while (*text) *at++ = *text++;
    *at = 0;
    return at;
}

/* The two lines for the current action, phase and result. */
static void compose(int phase)
{
    /* Working, done and failed lines per SdAutostart_Action. */
    static const char *const lines[3][3] = {
        {"REMOVING AUTOSTART", "AUTOSTART REMOVED", "AUTOSTART REMOVE FAILED"},
        {"INSTALLING AUTOSTART", "AUTOSTART INSTALLED", "AUTOSTART INSTALL FAILED"},
        {"RESTORING FLASH", "FLASH RESTORED", "FLASH RESTORE FAILED"},
    };
    int action = SdAutostart_action, code = SdAutostart_result;
    char *at;
    if (action < SdAutostart_Action_REMOVE || action > SdAutostart_Action_RESTORE) action = SdAutostart_Action_REMOVE;
    first[0] = second[0] = 0;
    if (phase == SdAutostart_Phase_WORKING) {
        put(first, lines[action][0]);
        put(second, "DO NOT TURN OFF THE CAMERA");
    } else if (phase == SdAutostart_Phase_DONE) {
        put(first, lines[action][1]);
    } else if (phase == SdAutostart_Phase_REFUSED) {
        put(first, code == SdAutostart_Error_BACKUP ? "THE BACKUP DID NOT FINISH"
                   : code == SdAutostart_Error_BATTERY ? "CHARGE THE BATTERY FIRST"
                   : code == SdAutostart_Error_MESSAGE ? "NO MESSAGE ON THE SCREEN" : "SD CARD CANNOT AUTOSTART");
        put(second, "FLASH NOT CHANGED");
    } else if (phase == SdAutostart_Phase_BACKUP) {
        put(first, "BACKING UP INTERNAL DATA");
        put(second, SdAutostart_backupProgress());
    } else {
        put(first, lines[action][2]);
        at = put(second, "ERROR -");
        if (code < 0) code = -code;
        if (code >= 10) *at++ = (char)('0' + code / 10 % 10);
        *at++ = (char)('0' + code % 10);
        *at = 0;
    }
}

static int length(const char *text)
{
    int count = 0;
    while (text[count]) count++;
    return count;
}

static void draw_line(int x, int y, int scale, const char *text)
{
    for (; *text; text++, x += CELL_W * scale) {
        const struct SdAutostart_glyph *glyph = glyphs;
        while (glyph < glyphs + sizeof glyphs / sizeof glyphs[0] && glyph->ch != *text) glyph++;
        if (glyph == glyphs + sizeof glyphs / sizeof glyphs[0]) continue;
        for (int row = 0; row < CELL_H; row++) {
            int column = 0;
            while (column < 5) {
                int start = column;
                if (!(glyph->rows[row] >> (4 - column) & 1)) { column++; continue; }
                while (column < 5 && glyph->rows[row] >> (4 - column) & 1) column++;
                x70_osd_fill_rect(x + start * scale, y + row * scale, (column - start) * scale, scale, TEXT_COLOR);
            }
        }
    }
}

void SdAutostart_drawMessage(void)
{
    int width = (int)x70_osd_frame_width(), height = (int)x70_osd_frame_height();
    int scale = width / 300, lines, columns, band_w, band_h, left, top, phase = SdAutostart_phase;
    if (scale < 1) scale = 1;
    if (scale > 3) scale = 3;
    compose(phase);
    /* One band for every phase, as wide as the longest line any phase shows: each phase's band
     * covers the last one's, on screens that keep what was drawn (X-T4). */
    lines = second[0] ? 2 : 1;
    columns = BAND_COLUMNS;
    band_w = (columns * CELL_W + 2 * PAD) * scale;
    band_h = (2 * CELL_H + LINE_GAP + 2 * PAD) * scale;
    left = (width - band_w) / 2;
    top = (height - band_h) / 2;
    x70_osd_fill_rect(left, top, band_w, band_h, BAND_COLOR);
    if (lines == 1) {
        draw_line(left + (band_w - length(first) * CELL_W * scale) / 2, top + (band_h - CELL_H * scale) / 2,
                  scale, first);
    } else {
        draw_line(left + (band_w - length(first) * CELL_W * scale) / 2, top + PAD * scale, scale, first);
        draw_line(left + (band_w - length(second) * CELL_W * scale) / 2,
                  top + (PAD + CELL_H + LINE_GAP) * scale, scale, second);
    }
    SdAutostart_drawnPhase = phase;
}

int SdAutostart_messageVisible(void)
{
    return SdAutostart_phase != SdAutostart_Phase_NONE && !SdAutostart_quiet;
}
