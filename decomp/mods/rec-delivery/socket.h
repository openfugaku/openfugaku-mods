#ifndef FM_REC_SOCKET_H
#define FM_REC_SOCKET_H
int FM_RecSocket_configure(int fd);
int FM_RecSocket_dial(const unsigned char *address, unsigned int gateway);
int FM_RecSocket_transfer(unsigned char *p, unsigned int bytes, int writing);
int FM_RecSocket_waitForInput(unsigned ms);
void FM_RecSocket_close(void);
#endif
