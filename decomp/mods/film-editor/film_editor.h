#ifndef FILM_EDITOR_H
#define FILM_EDITOR_H
/* Overlay object views (app/ui/render/ov48b_state.h), as in lib/menu. */
struct editor_text_object {
    unsigned char reserved_00[8];
    unsigned int identifier;
    unsigned char reserved_0c[0x3c - 0xc];
    unsigned int animated;
};
struct editor_object_list { struct editor_text_object *head, *tail; };
#endif
