#ifndef FOCAL_SPINNER_H
#define FOCAL_SPINNER_H

/* The spinner's width and height in pixels. */
#define FOCAL_SPINNER_SIZE 28.0f

/* Moves for as long as it is declared. Each step lays out the spinner alone,
 * not the page around it. */
void Focal_Spinner(void);
#define FOCAL_SPINNER(name) FOCAL_KEYED(name) Focal_Spinner()

#endif
