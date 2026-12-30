/* MENU STYLE across builds that link different styles: argv[1] is the menu
 * section on the SD card; with argv[2], the user then picks that style.
 * Prints the style in use and the section the next save writes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../preferences.c"

struct x70_menu_node ui_setup_menu_node;
void x70_menu_redraw(void) {}
int x70_settings_register(struct x70_settings_file *file, int period)
{
    (void)file; (void)period;
    return 0;
}
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, void *ticket)
{
    (void)file; (void)ticket;
}
/* Which renderers the image links; the Mach-O linker refuses an undefined weak symbol. */
#ifndef HOST_FOCALIZED_ONLY
#define HOST_FOCALIZED_ONLY 0
#endif
const unsigned char x70_menu_style_focalized_only = HOST_FOCALIZED_ONLY;
int x70_menu_style_has_focalized_ui(void) { return HOST_FOCALIZED_UI; }
int x70_menu_style_has_themes(void) { return 0; }
int x70_menu_style_has_extra_themes(void) { return 0; }
void menu_style_choice_icon(const struct x70_menu_item *item, unsigned int index, int x, int y, int selected)
{
    (void)item; (void)index; (void)x; (void)y; (void)selected;
}

int main(int argc, char **argv)
{
    static char text[512];
    struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text - 1);

    boot_settings();
    if (argc < 2 || x70_menu_settings.decode(argv[1], (int)strlen(argv[1])) < 0) return 1;
    if (argc > 2) x70_menu_style_set((enum x70_menu_style)atoi(argv[2]));
    if (x70_menu_settings.encode(&writer) < 0 || x70_json_finish(&writer) < 0) return 1;
    printf("%s %s\n", names[x70_menu_style_selected], text);
    return 0;
}
