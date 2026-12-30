/* Mbed TLS net_sockets uses read/write on POSIX. The X70 BSD socket layer
 * implements stream calls as recv/send, so bridge those two names here. This
 * source is ARM32-only; a host build uses the host C library directly.
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>

ssize_t read(int descriptor, void *buffer, size_t length)
{
    return recv(descriptor, buffer, length, 0);
}

ssize_t write(int descriptor, const void *buffer, size_t length)
{
    return send(descriptor, buffer, length, 0);
}
