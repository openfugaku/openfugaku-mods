/* Read-only catalog of the selected body's physical controls. */
#ifndef FUJIMOD_CONTROLS_H
#define FUJIMOD_CONTROLS_H

enum FM_ControlKind {
    FM_ControlKind_BUTTON,
    FM_ControlKind_TURNING,
    FM_ControlKind_POSITION,
};

struct FM_Control {
    const char *name;
    const char *label;
    enum FM_ControlKind kind;
    unsigned int position_count;
    const char *const *position_labels;
};

extern const struct FM_Control fujimod_control_catalog[];
extern const unsigned int fujimod_control_catalog_count;

unsigned int FM_Control_count(void);
/* Return nonzero and fill out for an in-range catalog index. */
int FM_Control_get(unsigned int index, struct FM_Control *out);

#endif
