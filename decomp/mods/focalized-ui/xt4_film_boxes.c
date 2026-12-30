/* The name of a film in the X-T4's FILM SIMULATION list, on the colors of that film's box.
 *
 * Newer bodies draw it so. The colors and sizes are those of the X-E5 1.12's own pictures (icon catalog ids
 * 0xff0001a1..0xff0001bd, the same in the X-T30 III, X-M5, X-T5, X-H2 and GFX100RF): the X-T4 has the fonts' film
 * logos but no such pictures. Lengths are on a 720x480 screen, as in LivePicker.h. The film keys are the X-T4's
 * (lib/menu-stock-choices/film-xt4). */
#include "xt4_film_boxes.h"

/* The keys of the three added films (lib/films/three-film-choice, FILM_BODY_FIRST). */
enum { ADDED_NOSTALGIC_NEG = 0x20, ADDED_REALA_ACE, ADDED_NEUTRAL };

#define RGB(r, g, b) (0xff000000u | (r) << 16 | (g) << 8 | (b))
#define BLACK RGB(0, 0, 0)
#define PAPER RGB(229, 229, 229)
#define GREEN RGB(0, 188, 22)
#define GREEN_DARK RGB(0, 135, 22)
#define GREEN_LIGHT RGB(94, 204, 102)
#define NEGATIVE RGB(30, 30, 30)
#define SAND RGB(169, 145, 88)
#define SILVER RGB(178, 178, 179)
#define ORANGE RGB(231, 85, 20)
#define CINEMA {{0, RGB(230, 10, 11)}, {138, RGB(242, 152, 6)}}

static const struct Focal_PickerBox
    provia = {.corner = PAPER, .stripe = {{0, GREEN}}, .body = RGB(25, 37, 171), .light_text = 1,
              .base = {{2, RGB(250, 235, 92)}, {8, BLACK}}},
    velvia = {.corner = PAPER, .stripe = {{0, GREEN}}, .body = PAPER, .side = RGB(0, 100, 188), .base = {{10, GREEN}}},
    astia = {.corner = PAPER, .stripe = {{0, GREEN}}, .body = SAND, .base = {{10, RGB(25, 37, 172)}}},
    classic_chrome = {.stripe = {{0, ORANGE}}, .body = RGB(245, 179, 45), .base = {{10, RGB(25, 25, 25)}}},
    pro_neg_hi = {.corner = PAPER, .stripe = {{0, GREEN}}, .body = SAND, .side = NEGATIVE,
                  .base = {{5, RGB(153, 0, 218)}, {5, BLACK}}},
    pro_neg_std = {.corner = PAPER, .stripe = {{0, GREEN}}, .body = SILVER, .side = NEGATIVE,
                   .base = {{5, RGB(161, 11, 93)}, {5, BLACK}}},
    classic_neg = {.stripe = {{112, RGB(31, 112, 255)}, {242, RGB(236, 219, 22)}, {350, RGB(255, 0, 66)}},
                   .body = GREEN_LIGHT, .base = {{10, GREEN_DARK}}},
    nostalgic_neg = {.corner = PAPER, .stripe = {{0, GREEN_DARK}}, .body = GREEN_LIGHT,
                     .base = {{2, PAPER}, {3, RGB(255, 0, 0)}, {7, RGB(255, 185, 0)}}},
    reala_ace = {.corner = PAPER, .slant = RGB(223, 184, 0), .stripe = {{0, BLACK}}, .body = GREEN_LIGHT,
                 .base = {{10, GREEN}}},
    eterna = {.stripe = CINEMA, .body = BLACK, .light_text = 1, .base = {{10, ORANGE}}},
    bleach_bypass = {.stripe = CINEMA, .body = RGB(186, 200, 206), .side = NEGATIVE, .base = {{10, ORANGE}}},
    acros = {.corner = PAPER, .stripe = {{0, GREEN}}, .body = SILVER, .base = {{10, BLACK}}},
    monochrome = {.stripe = {{0, GREEN}}, .body = SILVER, .base = {{10, PAPER}}},
    sepia = {.stripe = {{0, RGB(185, 221, 84)}}, .body = SILVER, .base = {{10, RGB(106, 57, 6)}}},
    /* Not a film of Fujifilm's: a gray scale over the gray of a gray card. */
    neutral = {.stripe = {{20, BLACK}, {260, PAPER}}, .body = RGB(205, 205, 205), .base = {{10, RGB(119, 119, 119)}}},
    /* What those bodies show for a film they have no box for: here, one from the card. */
    other = {.stripe = {{0, GREEN}}, .body = PAPER, .base = {{10, SILVER}}};

const struct Focal_PickerBox *Focalized_xppFilmBox(unsigned int key)
{
    /* A film with filters is a list in the list: its options' keys carry that list's number above the film's. */
    switch (key & 0xffffu) {
    case 0x0: return &provia;
    case 0x1: return &astia;
    case 0x3: return &velvia;
    case 0x5: return &sepia;
    case 0x7: case 0x8: case 0x9: case 0xa: case 0xb: return &monochrome;
    case 0xc: return &pro_neg_std;
    case 0xd: return &pro_neg_hi;
    case 0xe: return &classic_chrome;
    case 0xf: return &classic_neg;
    case 0x10: return &eterna;
    case 0x11: return &bleach_bypass;
    case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: return &acros;
    case ADDED_NOSTALGIC_NEG: return &nostalgic_neg;
    case ADDED_REALA_ACE: return &reala_ace;
    case ADDED_NEUTRAL: return &neutral;
    default: return &other;
    }
}
