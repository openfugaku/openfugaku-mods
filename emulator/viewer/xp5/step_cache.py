"""Development cache of guest states after completed walkthrough steps.

A guide step that walks the stock menu takes minutes of host time on the exact policy. With
`FUJIMOD_WALKTHROUGH_STEP_CACHE` naming a directory, the camera saves the exact session keyframe
after each completed menu-route or position step and a later run that takes the same steps from
the same base restores it instead of pressing the keys again. A state is saved only once the
guide has moved on to its next step, so a state whose assertions failed is never kept.

The restored steps press no keys: a cached run records their inputs as skipped in its execution
provenance (`cached_steps`) and is for iterating on a guide, not release evidence."""
import hashlib
import json
from pathlib import Path


class StepCache:
    def __init__(self, directory, identity):
        self.directory = Path(directory)
        self.directory.mkdir(parents=True, exist_ok=True)
        self.identity = hashlib.sha256(json.dumps(identity, sort_keys=True).encode()).hexdigest()

    def _stem(self, chain):
        return self.directory / hashlib.sha256(
            json.dumps([self.identity, chain], sort_keys=True).encode()).hexdigest()

    def load(self, chain):
        """(keyframe bytes, state) of the state after these steps, or None."""
        stem = self._stem(chain)
        keyframe, state = stem.with_suffix('.keyframe'), stem.with_suffix('.json')
        if not keyframe.is_file() or not state.is_file():
            return None
        return keyframe.read_bytes(), json.loads(state.read_text())

    def save(self, chain, keyframe, state):
        stem = self._stem(chain)
        # The state file is written last: a reader needs both.
        stem.with_suffix('.keyframe').write_bytes(keyframe)
        stem.with_suffix('.json').write_text(json.dumps(state, sort_keys=True))
