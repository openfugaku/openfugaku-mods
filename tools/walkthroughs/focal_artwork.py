"""Artwork Focalized UI rasterizes, with the data it read for each id.

Focalized UI keeps stock artwork in its own atlases instead of stock's drawn
object lists. A cell is rasterized from the data the bitmap getter answers
for its id (lib/vectors x70_vectors_stock_draw_with) and passes through
Focalized_x70PrepareVector first, which receives the atlas entry and the
resource pointer the renderer is about to draw. Recording that call shows
what Focalized UI drew for an id since the log was last cleared: an id kept
from an earlier rasterization is drawn again only after its data changed
(FM_Vectors_artworkChanged).

    with FocalArtwork(camera) as artwork:
        ...
        artwork.clear()
        ...
        artwork.drawn()   # [(resource id, data address)] in draw order

A build without Focalized UI draws every menu through stock and records
nothing. Observation only: the probe reads registers and memory and never
changes execution.
"""
from emulator.viewer.probe_table import ProbeTable


class FocalArtwork:
    def __init__(self, camera):
        self.camera = camera
        address = camera.symbols.get('Focalized_x70PrepareVector')
        self.address = address & ~1 if address is not None else None
        self._log = []

    def _hit(self, cpu):
        from fujimod.emulator import registers
        entry = int(cpu.reg_read(registers.R0))
        resource = int(cpu.reg_read(registers.R1))
        if entry and resource:
            # struct x70_vector starts with its id; the second argument
            # points at the resource the renderer draws.
            self._log.append((self.camera.word(entry), self.camera.word(resource)))

    def clear(self):
        self._log.clear()

    def drawn(self):
        return list(self._log)

    def __enter__(self):
        camera = self.camera
        if self.address is None:
            return self
        if not hasattr(camera, '_observation_probes'):
            camera._observation_probes = ProbeTable()
        camera._probes.setdefault(self.address, [])
        camera._observation_probes.setdefault(self.address, []).append(self._hit)
        if camera.board.instruction_observer is None:
            camera.board.instruction_observer = camera._breakpoint
        self._refresh()
        return self

    def __exit__(self, *exc):
        camera = self.camera
        if self.address is None:
            return False
        callbacks = camera._observation_probes.get(self.address, [])
        if self._hit in callbacks:
            callbacks.remove(self._hit)
        if not callbacks:
            camera._observation_probes.pop(self.address, None)
            if not camera._probes.get(self.address):
                camera._probes.pop(self.address, None)
        self._refresh()
        return False

    def _refresh(self):
        for core in (0, 1):
            self.camera.board.native.instruction_points(core, sorted(self.camera._probes))
