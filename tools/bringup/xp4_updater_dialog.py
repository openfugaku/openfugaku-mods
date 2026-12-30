"""Answer a stock XP4 updater's prompts from a firmware's declared dialog.

The dialog is the `dialog` object of the firmware's `updater-emulator.json`
(`tools/verify_xp4_updater_emulator.py`): exact RGB crops of the title, the
footer and the choice list, the prompt each answer waits for, and the key
that answers it. A key is an ADC channel and sample, or a GPIO pad whose
pressed and idle levels the verifier resolves from the body catalog. The
signatures are deliberately exact: an unfamiliar screen waits rather than
pressing a button on it. A null signature is not yet observed on this body,
so that screen also waits. This helper does not qualify or record a stage.
"""
import hashlib


def classify(image, dialog):
    """The declared prompt `image` shows, or None."""
    if dialog['frame'] is None or image.size != tuple(dialog['frame']):
        return None
    image = image.convert('RGB')
    def digest(box):
        return hashlib.sha256(image.crop(tuple(box)).tobytes()).hexdigest()
    # A null signature never equals a digest, so an unobserved prompt waits.
    if digest(dialog['title']['box']) != dialog['title']['sha256']:
        return None
    footer = digest(dialog['footer']['box'])
    if footer == dialog['footer']['opening']:
        return 'opening'
    if footer != dialog['footer']['choice']:
        return None
    choice = digest(dialog['choices']['box'])
    return next((kind for kind in ('body', 'cancel', 'ok') if dialog['choices'][kind] == choice), None)


def _adc_only(dialog):
    """The default key resolution: an ADC channel and sample, released to the dialog's release sample."""
    def resolve(key):
        if isinstance(key, int):
            return key, None, dialog['release_sample']
        return key['channel'], key['sample'], dialog['release_sample']
    return resolve


class Dialog:
    """Produce a key action only for the next observed prompt or release.

    `resolve(key)` gives (pad, pressed, released) for a key: the pad is an ADC
    channel (int) or a (port, pin) pair, and the values are the sample or GPIO
    level that press and release apply. The DISP/BACK key held from power-on
    is released on the first opening prompt; each step then waits `idle_ticks`,
    presses on its prompt for `pulse_ticks` and releases.
    """
    def __init__(self, dialog, held, resolve=None):
        resolve = resolve or _adc_only(dialog)
        self.held = resolve(held)
        self.steps = []
        for step in dialog['steps']:
            pad, pressed, released = resolve(step)
            self.steps.append((step['prompt'], pad, pressed, released))
        self.release = dialog['release_sample']
        self.pulse_ticks = dialog['pulse_ticks']
        self.idle_ticks = dialog['idle_ticks']
        self.index = 0
        self.state = 'boot-held'
        self.deadline = None
        self.confirmation_tick = None
        self.actions = []

    def final_press(self):
        """Whether the key now pressed is the last step's."""
        return self.state == 'pressed' and self.index == len(self.steps) - 1

    def _record(self, action, tick):
        pad, value = action
        self.actions.append(dict(pad=pad, value=value, tick=tick))
        return action

    def observe(self, kind, tick):
        action = None
        if self.state == 'boot-held' and kind == 'opening':
            pad, _, released = self.held
            action = (pad, released)
            self.deadline = tick + self.idle_ticks
            self.state = 'idle'
        elif self.state == 'idle' and tick >= self.deadline:
            self.state = 'await-prompt'
        elif self.state == 'pressed' and tick >= self.deadline:
            _, pad, _, released = self.steps[self.index]
            action = (pad, released)
            self.index += 1
            self.deadline = tick + self.idle_ticks
            if self.index == len(self.steps):
                self.confirmation_tick = tick
                self.state = 'complete'
            else:
                self.state = 'idle'
        if self.state == 'await-prompt' and kind == self.steps[self.index][0]:
            _, pad, pressed, _ = self.steps[self.index]
            action = (pad, pressed)
            self.deadline = tick + self.pulse_ticks
            self.state = 'pressed'
        if action is not None:
            self._record(action, tick)
        return action
