#ifndef FM_FREESTANDING_FCNTL_H
#define FM_FREESTANDING_FCNTL_H

#define F_GETFL 3
#define F_SETFL 4
#define O_NONBLOCK 04000

int fcntl(int descriptor, int command, ...);

#endif
