"""Require two consecutive qualified frame samples, never historical hashes."""
class PublicationPair:
    def __init__(self):
        self.previous = None

    def observe(self, digest):
        accepted = digest is not None and digest == self.previous
        self.previous = digest
        return accepted
