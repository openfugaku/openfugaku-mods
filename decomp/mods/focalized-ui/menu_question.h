#ifndef FOCALIZED_MENU_QUESTION_H
#define FOCALIZED_MENU_QUESTION_H

/* A question the menu asks before a row's direct operation. The body
 * answers from its row declarations; the menu only presents it. */

#include "Confirmation.h"
#include "fm_menu.h"

/* Fill the question of row "row"; 0 when the row asks none. */
int Focalized_menuQuestion(FM_MenuId row, struct Focal_Confirmation *out);
/* Do what row "row" asked; 1 when it was done. */
int Focalized_menuQuestionAccepted(FM_MenuId row);

#endif
