#ifndef CONTROLS_DIAL_PAGE_H
#define CONTROLS_DIAL_PAGE_H
/* DIAL SETTING's data, for the page a menu interface draws
 * (focalized-ui/xpp/dial_setting.c). Everything here is the saved
 * controls.dial section and the actions this build enrolled. */

#include "dial_body.h"

/* A place is an index into Controls_dialBody.places. */
enum { CONTROLS_DIAL_CHOICES = 64 };

/* Positions run clockwise as engraved, not in the catalog's saved order. */
unsigned int Controls_dialPositions(int place);
const char *Controls_dialPositionName(int place, unsigned int position);

/* The action a place holds; 0 is its stock function. A place with an
 * own_action (the drive dial) reads stock while every position keeps its own. */
int Controls_dialAction(int place);
/* The actions a place can hold, stock first; at most CONTROLS_DIAL_CHOICES. */
unsigned int Controls_dialChoices(int place, unsigned char *actions);
/* Its name on that place: a press selects the next value, "NEXT ISO". The
 * stock action is named for what the camera does with the place. */
const char *Controls_dialActionName(int place, int action);
/* For a narrow row, and the camera font's icon (0: none). */
const char *Controls_dialActionBrief(int place, int action);
unsigned short Controls_dialActionGlyph(int action);
/* Another place that holds this action, or -1. A press repeats a function as
 * the Fn buttons do and is never such a place. */
int Controls_dialOwner(int action, int place);
/* Gives the place the action; the place that held it returns to stock. */
void Controls_dialAssign(int place, int action);

/* The list an action's values come from, and the entry at a position. */
unsigned int Controls_dialValues(int place);
int Controls_dialValue(int place, unsigned int position);
/* Whether the position can have the value: ADV. 1 and ADV. 2 stay on their own
 * positions of the drive dial. */
int Controls_dialTakes(int place, unsigned int position, unsigned int value);
void Controls_dialSetValue(int place, unsigned int position, unsigned int value);
/* A value whose caption is too wide for the dial: its icon in the camera's
 * font and a short name, or 0 when the caption fits. */
unsigned short Controls_dialValueGlyph(int place, unsigned int value, const char **brief);
/* A value's caption resource in the camera's text, or 0: use its label. */
unsigned int Controls_dialValueResource(int place, unsigned int value);
void Controls_dialValueLabel(int place, unsigned int value, char *out, unsigned int capacity);
/* On a place with an own_action: the position does not have its own value. */
int Controls_dialPositionMoved(int place, unsigned int position);

/* Every position back to its stock value. */
void Controls_dialReset(int place);
/* The last assignment or reset can be taken back until another change
 * or Controls_dialForget. Undo puts back both controls with their values. */
int Controls_dialCanUndo(void);
void Controls_dialUndo(void);
void Controls_dialForget(void);
#endif
