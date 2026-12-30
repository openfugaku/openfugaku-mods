"""File locks used by the camera queue on Unix and Windows."""
try:
    from fcntl import flock, LOCK_EX, LOCK_NB, LOCK_UN
except ImportError:
    import errno
    import msvcrt

    LOCK_EX = 1
    LOCK_NB = 2
    LOCK_UN = 4

    def flock(file, operation):
        file.seek(0)
        if operation == LOCK_UN:
            msvcrt.locking(file.fileno(), msvcrt.LK_UNLCK, 1)
        elif operation == LOCK_EX | LOCK_NB:
            try:
                msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError as error:
                if error.errno in (errno.EACCES, errno.EAGAIN, errno.EDEADLK):
                    raise BlockingIOError(errno.EAGAIN, 'lock held') from error
                raise
        else:
            raise ValueError('unsupported queue lock operation')


def held(path):
    """Whether any open file, this process's included, holds path's lock now."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('a') as lock:
        try:
            flock(lock, LOCK_EX | LOCK_NB)
        except BlockingIOError:
            return True
    return False
