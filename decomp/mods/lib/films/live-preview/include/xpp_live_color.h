#ifndef XPP_LIVE_COLOR_H
#define XPP_LIVE_COLOR_H

/* Processor register contract (the target header's XPP_LIVE_COLOR_BASE); firmware shadows and
 * producers are target bindings. */
#define FILM_LIVE_COLOR_BASE XPP_LIVE_COLOR_BASE

/* Queue a full native color publication; REC only, -16 otherwise. The native
 * settings service drains it after its own apply and suspension gate. */
int film_live_request_refresh(void);

/* Confirm a full native refresh at or after the requested publication. */
int film_live_request_tracked_refresh(unsigned int *ticket);
int film_live_refresh_ready(unsigned int ticket, unsigned int *tick);

#endif
