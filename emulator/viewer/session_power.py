"""Host session power lifecycle, independent of a firmware teardown protocol.

Off freezes execution. On constructs a fresh board through the selected
factory. Switching off changes no guest reset vector, callback, RAM word
or peripheral state.
"""


class SessionPower:
    def __init__(self, factory):
        self.factory = factory
        self.on = True
        self.generation = 0

    def power_off(self):
        self.on = False

    def power_on(self):
        if self.on:
            return None
        board = self.factory()
        self.on = True
        self.generation += 1
        return board

    def state(self):
        return dict(on=self.on,
                    generation=self.generation, mechanism='host stop / fresh factory cold boot')
