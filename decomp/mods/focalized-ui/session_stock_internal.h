#ifndef FOCALIZED_SESSION_STOCK_INTERNAL_H
#define FOCALIZED_SESSION_STOCK_INTERNAL_H

#include "session_platform.h"
#include "session.h"
#include "api.h"
#include "x70_menu.h"

/* The deepest ancestry the session walks or copies. */
#define SESSION_MAX_DEPTH 10

/* SHOOTING, SET-UP or PLAYBACK: the roots stock's mode follows. */
int Focalized_topRoot(const struct x70_menu_node *node);
/* The top root above `node`, or 0. */
const struct x70_menu_node *Focalized_rootAbove(const struct x70_menu_node *node);

void Focalized_sessionRootClear(void);
/* A handoff's row is under another stock root: switch stock's root first. */
int Focalized_sessionRootRequest(const struct x70_menu_node *root);
enum Focalized_StockStatus Focalized_sessionRootStep(void);

#endif
