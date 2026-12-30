#ifndef FOCAL_CHANGED_DOT_H
#define FOCAL_CHANGED_DOT_H

struct Focal_ChangedDotProps {
    unsigned short size;
};

void Focal_ChangedDot(struct Focal_ChangedDotProps props);
#define FOCAL_CHANGED_DOT(...) Focal_ChangedDot((struct Focal_ChangedDotProps){__VA_ARGS__})

#endif
