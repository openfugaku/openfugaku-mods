#ifndef FOCAL_CHECKBOX_H
#define FOCAL_CHECKBOX_H

/* A check box: the accent filled with a check when checked, else an outline. */
struct Focal_CheckboxProps {
    int checked;
    unsigned char accent;
};

void Focal_Checkbox(struct Focal_CheckboxProps props);
#define FOCAL_CHECKBOX(...) Focal_Checkbox((struct Focal_CheckboxProps){__VA_ARGS__})

#endif
