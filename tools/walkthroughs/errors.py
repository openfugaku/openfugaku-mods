"""Exception types shared by walkthrough execution and camera adapters."""


class WalkthroughTimeLimit(BaseException):
    """One walkthrough exceeded its CPU-time limit."""
