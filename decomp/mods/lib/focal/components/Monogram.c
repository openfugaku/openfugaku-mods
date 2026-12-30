#include "Monogram.h"
#include "components_internal.h"
#include "focal_layer_gl.h"

static int lowercase(char letter)
{
    return letter >= 'a' && letter <= 'z';
}

static char capital(char letter)
{
    return lowercase(letter) ? (char)(letter - 'a' + 'A') : letter;
}

static Clay_TextElementConfig letter_style(char letter, unsigned int size, unsigned int font,
                                           Clay_Color ink)
{
    return (Clay_TextElementConfig){.fontSize = lowercase(letter) ? size * 3u / 4u : size,
        .fontId = font, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE};
}

float Focal_Monogram_letterWidth(char letter, unsigned int size, unsigned int font)
{
    const char glyph = capital(letter);
    Clay_TextElementConfig style = letter_style(letter, size, font, (Clay_Color){0});
    return Focal_measureText((Clay_StringSlice){.length = 1, .chars = &glyph, .baseChars = &glyph},
                             &style).width;
}

void Focal_Monogram_letters(const char *letters, unsigned int count,
                            unsigned int size, unsigned int font, Clay_Color ink)
{
    FOCAL_COMPONENT(MonogramLetters) {
        CLAY(FOCAL_ID("letters"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                       .childAlignment = {.y = CLAY_ALIGN_Y_BOTTOM}},
        }) {
            for (unsigned int i = 0; i < count; ++i) {
                const char glyph = capital(letters[i]);
                CLAY_TEXT(Focal_text(&glyph, 1), letter_style(letters[i], size, font, ink));
            }
        }
    }
}

void Focal_Monogram(const char *letters, float size, Clay_Color ink)
{
    FOCAL_COMPONENT(Monogram) {
        static const float proportions[] = {0, 0.68f, 0.54f, 0.40f, 0.32f};
        unsigned int count = 0;
        while (count < 4 && letters[count]) ++count;
        CLAY(FOCAL_ID("tile"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .cornerRadius = Focal_Material_corners(Focal_theme()->material, size * 0.18f),
            .border = {.color = ink, .width = CLAY_BORDER_OUTSIDE(2)},
        }) {
            Focal_Monogram_letters(letters, count, size * proportions[count], FOCAL_LAYER_GL_FONT_HEAVY, ink);
        }
    }
}
