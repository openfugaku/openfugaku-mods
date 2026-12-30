#ifndef FM_FREESTANDING_SIGNAL_H
#define FM_FREESTANDING_SIGNAL_H

#define SIGPIPE 13
#define SIG_IGN ((void (*)(int)) 1)

void (*signal(int number, void (*handler)(int)))(int);

#endif
