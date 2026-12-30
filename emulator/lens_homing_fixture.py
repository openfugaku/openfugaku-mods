"""Declared startup lens inputs using the initial wire grammar and feedback."""
from tools.emulator.prepare.board_inputs import BootInputs
from .hardware import UnsupportedDevice
from .pulse_devices import PulseOutputs


HOMING_PROFILE = 'declared-lens-startup-homing-lattice-unmeasured'


def _words(text):
    return tuple(int(word, 16) for word in text.split())


# (phase, completed words, channel4 edges, direction, response IRQ, GPIO target)
FOCUS_COMMANDS = (
    ('initial1', _words('2850 2C00 0400 0800 0230 15E0 0C7D 184A 1C39 2031 242A 1280 3850 D3F7 D800 3EC0'), 0, 1, 14, None),
    ('move4', _words('D800 3CC0 D3F5 D3F7 2800 2C00 04E0 0800 0000 1401 0C7D 187D 1C7D 207D 247D 1280 3850 D800 3E80'), 7, 0, 14, None),
    ('search5', _words('D800 3C80 D3F5 D3F7 2800 2C00 0400 0819 0030 15E0 0C7D 184A 1C39 2031 242A 1280 3850 D800 3E80'), 1, 0, 8, 1),
    ('move7', _words('D800 3C80 D3F5 D3F7 2800 2C00 0400 0802 0000 1401 0C7D 187D 1C7D 207D 247D 1280 3850 D800 3E80'), 64, 0, 14, None),
    ('settle8', _words('D800 3C80 0003 D800 3C80 28A0 2C00 0400 0800 0032 15E0 0C7D 184A 1C39 2031 242A 1280 3850 D800 3E80'), 0, 0, 14, None),
    ('search9', _words('D800 3C80 D3F5 D3F7 2800 2C00 0400 0832 0202 1401 0C7D 187D 1C7D 207D 247D 1280 3850 D800 3EC0'), 65, 1, 8, 0),
    ('target15', _words('D800 3CC0 020F D800 3CC0 D3F5 D3F7 2800 2CA0 04A0 0802 15E0 0C65 183C 1C31 202A 2424 1280 023E 3850 D800 3EC0'), 69, 1, 14, None),
)
IRIS_COMMANDS = (
    ('initial1', _words('4005 7C00 4004 5401 4C4B 584B 5C4B 604B 644B 5280 78D0 68A0 6D40 45C0 4802 7E80'), 0, 0, 12, None),
)
COMMANDS = {'focus': FOCUS_COMMANDS, 'iris': IRIS_COMMANDS}
INITIAL_INDICES = {'focus': 61, 'iris': 77}
CLEANUP = {'focus': _words('D3F5 D800 3C40 D3F4 D3F4'), 'iris': (0x7c00,)}
ASSUMPTIONS = (
    'Unmeasured virtual coordinate starts at0; home GPIO0/pin0 is high iff coordinate>=8.',
    'Mode2 finite wire quantities supply one unsigned channel4 event per32 wire units; channel0 receives floor(events/4).',
    'Search5 supplies one event to coordinate8; search9 supplies65 reverse events to coordinate7, then holds until actual D801.',
    'Initial quantity0/option1 and settle quantity0 are acknowledged without count events; stock alone advances settle software phase.',
    'The response delay schedules a declared external input burst; it is not a motor rate, encoder measurement or time-derived count.',
    'Other trajectories, configuration, count sources, GPIO thresholds and electrical polarities are unsupported.',
)


class LensHomingFixture:
    native_dependencies = frozenset()
    MAX_WORDS = 220

    def __init__(self, board, response_ticks=400000):
        if type(response_ticks) is not int or not 1 <= response_ticks < 1 << 64:
            raise ValueError('Lens homing response delay must be a positive integer')
        self.board, self.response_ticks = board, response_ticks
        self.registers = {}
        self.word_count = 0
        self.buffers = {'focus': [], 'iris': []}
        self.next_command = {'focus': 0, 'iris': 0}
        self.pending = {'focus': None, 'iris': None}
        self.cleanup = {'focus': 0, 'iris': 0}
        self.responses = {'focus': 0, 'iris': 0}
        self.coordinate, self.gpio_level = 0, 0
        board.record('Declared lens startup input fixture', profile=HOMING_PROFILE,
                     assumptions=list(ASSUMPTIONS),
                     limits='Only initial axis transactions and their explicit external input lattice; firmware owns every callback and completion')

    def contains(self, address, size):
        return False

    def _devices(self):
        controls = [device for device in self.board.devices if type(device) is BootInputs]
        pulses = [device for device in self.board.devices if type(device) is PulseOutputs]
        if (len(controls) != 1 or len(pulses) != 1
                or pulses[0].counter_input_profile != PulseOutputs.COUNTER_LENS_PROFILE):
            raise UnsupportedDevice('Lens input requires unique GPIO and named counter input devices')
        if controls[0].gpio_input_pin(0, 0) != self.gpio_level:
            raise UnsupportedDevice('Lens GPIO input changed outside its declared threshold')
        return controls[0], pulses[0]

    def _route(self, irq, owner):
        banks = getattr(getattr(self.board, 'interrupts', None), 'banks', ())
        if len(banks) != 2 or any(type(getattr(bank, 'enabled', None)) is not int or bank.enabled < 0 for bank in banks):
            raise UnsupportedDevice('Lens input requires two typed IRQ banks')
        targets = [core for core, bank in enumerate(banks) if bank.enabled & (1 << irq)]
        if targets != [owner]:
            raise UnsupportedDevice(f'Lens input requires one enabled owner route for physical IRQ{irq:#x}')

    @staticmethod
    def _axis_configuration(axis, sequence):
        bank = 0 if axis == 'focus' else 1
        return {word & 0xfc00: word & 0x3ff for word in sequence if word >> 14 == bank}

    @staticmethod
    def _counter_state(pulses):
        state = {}
        for channel in (4, 0):
            base = pulses._counter_configuration(channel)
            generation = pulses.counter_generations[channel]
            if type(generation) is not int or generation < 1:
                raise UnsupportedDevice('Lens counter generation changed')
            state[channel] = (generation, pulses.registers[base + 8])
        return state

    def _request(self, axis, events, prospective):
        stage = self.next_command[axis]
        phase, sequence, edges, direction, irq, level = COMMANDS[axis][stage]
        owner = events[-1]['cpu']
        if (tuple(event['word'] for event in events) != sequence
                or any(type(event['word']) is not int or type(event['cpu']) is not int
                       or event['cpu'] != owner or type(event['tick']) is not int
                       or not 0 <= event['tick'] <= self.board.virtual_ticks for event in events)
                or any(a['tick'] > b['tick'] for a, b in zip(events, events[1:]))):
            raise UnsupportedDevice(f'Lens {axis}/{phase} requires its complete ordered transaction')
        configuration = self._axis_configuration(axis, sequence)
        if any(prospective.get(address) != value for address, value in configuration.items()):
            raise UnsupportedDevice('Lens retained register bank differs from its transaction')
        _, pulses = self._devices()
        counters = self._counter_state(pulses) if edges else None
        if counters is not None and any(value != 0 for _, value in counters.values()):
            raise UnsupportedDevice('Lens motion requires reset counters before its external edges')
        return dict(stage=stage, phase=phase, owner=owner, configuration=configuration,
                    requested_tick=self.board.virtual_ticks,
                    due_tick=self.board.virtual_ticks + self.response_ticks,
                    state='pending-input', counters=counters,
                    word_indices=[event['index'] for event in events],
                    word_ticks=[event['tick'] for event in events],
                    accepted_word_count=self.word_count + 1)

    def receive(self, core, word, registers):
        if (type(core) is not int or core not in (0, 1) or type(word) is not int or not 0 <= word <= 0xffff
                or type(registers) is not dict or self.word_count >= self.MAX_WORDS
                or type(self.board.virtual_ticks) is not int or self.board.virtual_ticks < 0):
            raise UnsupportedDevice('Lens input requires typed bounded completed words/registers')
        prospective = dict(self.registers)
        prospective[word & 0xfc00] = word & 0x3ff
        if any(type(address) is not int or type(value) is not int for address, value in registers.items()) or registers != prospective:
            raise UnsupportedDevice('Lens endpoint register retention differs from completed words')
        bank = word >> 14
        axis = 'iris' if bank == 1 else 'focus' if bank in (0, 3) else None
        event = dict(cpu=core, word=word, tick=self.board.virtual_ticks, index=self.word_count)
        pending = self.pending.get(axis) if axis is not None else None
        if pending is not None:
            self._validate(axis, pending)
            if (axis != 'focus' or pending['state'] != 'awaiting-stop-word'
                    or word != 0xd801 or core != pending['owner']):
                raise UnsupportedDevice(f'Lens {axis} word arrived before its declared external response/stop')
            pending.update(state='pending-stop-response', stop_word=word,
                           stop_tick=self.board.virtual_ticks,
                           stop_index=self.word_count,
                           due_tick=self.board.virtual_ticks + self.response_ticks)
            self.registers = prospective
            self.word_count += 1
            return

        request = None
        request_axis = axis
        if axis is not None:
            stage = self.next_command[axis]
            if stage == len(COMMANDS[axis]):
                index = self.cleanup[axis]
                if index >= len(CLEANUP[axis]) or word != CLEANUP[axis][index]:
                    raise UnsupportedDevice(f'Later lens {axis} transaction is unsupported')
                self.cleanup[axis] += 1
                self.buffers[axis] = []
            else:
                phase, sequence, *_ = COMMANDS[axis][stage]
                buffer = self.buffers[axis]
                candidate = [*buffer, event]
                strobe = ((word >> 10) & 15) == 15 and word & 0x200 and bank in (0, 1)
                if strobe:
                    if stage == 0 and self.word_count != INITIAL_INDICES[axis]:
                        raise UnsupportedDevice('Lens initial command ordinal differs from the declared cold transaction')
                    if len(candidate) != len(sequence):
                        raise UnsupportedDevice('Lens command requires its complete wire transaction')
                    request = self._request(axis, candidate, prospective)
                    self.buffers[axis] = []
                else:
                    if stage > 0 and tuple(item['word'] for item in candidate) != sequence[:len(candidate)]:
                        raise UnsupportedDevice(f'Lens {axis}/{phase} wire order differs')
                    self.buffers[axis] = candidate[-len(sequence) + 1:] if stage == 0 else candidate

        self.registers = prospective
        self.word_count += 1
        if request is not None:
            self.pending[request_axis] = request
            self.board.record('Declared lens transaction accepted', axis=request_axis, phase=request['phase'],
                              owner=core, due_tick=request['due_tick'])

    def _passive_iris_option(self, core):
        """Permit only the repeated nonstrobe word after this complete ledger."""
        self._completed_homing(core)
        if type(self.registers.get(0x7c00)) is not int or self.registers[0x7c00] != 0x80:
            raise UnsupportedDevice('Passive iris option retention changed its nonstrobe register')

    def _completed_homing(self, core):
        for axis in COMMANDS:
            if (type(self.next_command[axis]) is not int
                    or self.next_command[axis] != len(COMMANDS[axis])
                    or type(self.responses[axis]) is not int
                    or self.responses[axis] != len(COMMANDS[axis])
                    or type(self.cleanup[axis]) is not int
                    or self.cleanup[axis] != len(CLEANUP[axis])
                    or self.pending[axis] is not None or self.buffers[axis] != []):
                raise UnsupportedDevice('Passive iris option retention requires complete cold homing/cleanup')
        if len(self.words) <= INITIAL_INDICES['iris']:
            raise UnsupportedDevice('Passive iris option retention lacks its initial transaction')
        initial = self.words[INITIAL_INDICES['iris']]
        if (type(initial) is not dict or type(initial.get('cpu')) is not int or initial['cpu'] != core
                or type(initial.get('word')) is not int or initial['word'] != IRIS_COMMANDS[0][1][-1]):
            raise UnsupportedDevice('Post-homing iris changed its initial owner or transaction')

    def _post_iris_word(self, core, word, prospective):
        post = deepcopy(self.post_iris)
        if (type(post.get('word_indices')) is not list
                or type(post.get('responses')) is not int):
            raise UnsupportedDevice('Post-homing iris word/response ledger changed')
        if post['state'] == 'initial':
            self._passive_iris_option(core)
            if (post['word_indices'] != [] or post['responses'] != 0
                    or word != POST_IRIS_WORDS[1] or not self.words
                    or self.words[-1]['word'] != POST_IRIS_WORDS[0]
                    or self.words[-1]['cpu'] != core):
                raise UnsupportedDevice('Post-homing iris requires the preceding same-owner7C80')
            post.update(state='collecting', owner=core, word_indices=[len(self.words) - 1])
        elif post['state'] == 'awaiting-cleanup':
            self._validate_post_iris()
            if word != 0x7c00 or core != post['owner']:
                raise UnsupportedDevice('Post-homing iris requires its actual same-owner7C00 cleanup')
            post.update(state='complete', cleanup_index=len(self.words))
            return post
        elif post['state'] != 'collecting':
            raise UnsupportedDevice('Later iris input requires an additional declared contract')
        self._completed_homing(core)
        prior = post['word_indices']
        if (post['responses'] != 0 or type(post.get('owner')) is not int or post['owner'] != core
                or not 1 <= len(prior) < len(POST_IRIS_WORDS)
                or any(type(i) is not int or not 0 <= i < len(self.words) for i in prior)):
            raise UnsupportedDevice('Post-homing iris collecting ledger changed')
        indices = prior + [len(self.words)]
        events = [self.words[i] for i in prior] + [dict(cpu=core, word=word, tick=self.board.virtual_ticks)]
        if (indices != list(range(indices[0], indices[0] + len(indices)))
                or any(type(e) is not dict or type(e.get('word')) is not int
                       or type(e.get('cpu')) is not int or e['cpu'] != core
                       or type(e.get('tick')) is not int or not 0 <= e['tick'] <= self.board.virtual_ticks for e in events)
                or tuple(e['word'] for e in events) != POST_IRIS_WORDS[:len(events)]
                or any(a['tick'] > b['tick'] for a, b in zip(events, events[1:]))):
            raise UnsupportedDevice('Post-homing iris requires its whole exact same-owner ordered tail')
        post['word_indices'] = indices
        if len(indices) == len(POST_IRIS_WORDS):
            configuration = self._axis_configuration('iris', POST_IRIS_WORDS)
            if any(prospective.get(a) != v for a, v in configuration.items()):
                raise UnsupportedDevice('Post-homing iris configuration differs from its whole tail')
            post.update(state='pending-response', configuration=configuration,
                        requested_tick=self.board.virtual_ticks,
                        due_tick=self.board.virtual_ticks + self.response_ticks)
        return post

    def _validate_post_iris(self):
        post = self.post_iris
        indices = post.get('word_indices')
        if (post['state'] not in ('pending-response', 'awaiting-cleanup')
                or type(post.get('responses')) is not int
                or post['responses'] != (0 if post['state'] == 'pending-response' else 1)
                or type(post.get('owner')) is not int or post['owner'] not in (0, 1)
                or type(indices) is not list or len(indices) != len(POST_IRIS_WORDS)
                or any(type(i) is not int or not 0 <= i < len(self.words) for i in indices)
                or indices != list(range(indices[0], indices[0] + len(indices)))
                or type(post.get('requested_tick')) is not int or type(post.get('due_tick')) is not int
                or post['due_tick'] != post['requested_tick'] + self.response_ticks):
            raise UnsupportedDevice('Post-homing iris pending ledger changed')
        self._completed_homing(post['owner'])
        events = [self.words[i] for i in indices]
        configuration = self._axis_configuration('iris', POST_IRIS_WORDS)
        retained = post.get('configuration')
        if (any(type(e) is not dict or type(e.get('word')) is not int
                or type(e.get('cpu')) is not int or e['cpu'] != post['owner']
                or type(e.get('tick')) is not int or not 0 <= e['tick'] <= self.board.virtual_ticks for e in events)
                or tuple(e['word'] for e in events) != POST_IRIS_WORDS
                or events[-1]['tick'] != post['requested_tick']
                or any(a['tick'] > b['tick'] for a, b in zip(events, events[1:]))
                or type(retained) is not dict or any(type(v) is not int for v in retained.values())
                or retained != configuration
                or any(type(self.registers.get(a)) is not int or self.registers[a] != v for a, v in configuration.items())):
            raise UnsupportedDevice('Post-homing iris retained transaction/configuration changed')
        if (post['state'] == 'awaiting-cleanup'
                and (type(post.get('delivery_tick')) is not int
                     or not post['due_tick'] <= post['delivery_tick'] <= self.board.virtual_ticks)):
            raise UnsupportedDevice('Post-homing iris cleanup lacks its timed response')

    def _post_complete_option_word(self, core, word):
        """One stock A17338/A17260(0,1) option write after actual cleanup.

        The completed first response is historical: its retained7C80 became
        live7C00 through the stock cleanup. Validate the archived tail and
        replay the accepted wire bank, without changing that first ledger.
        No firmware fields, function PCs or callback predicates are consumed.
        """
        if self.post_complete_option is not None and self.continuation_profile in POST_COMPLETE_REPEAT_BASES:
            marker=self._validate_passive_iris_options(core)
            command=marker.get('command')
            end=marker['original_option']['word_index']+1+len(marker['word_indices'])
            if command is not None:
                if command['state']=='complete':end+=len(POST_IRIS_WORDS)
                elif command['state']!='initial' or marker['word_indices']:
                    raise UnsupportedDevice('Preview iris passive option must surround its one whole command')
            if (word!=0x7c80 or len(marker['word_indices'])>=POST_COMPLETE_REPEAT_LIMIT
                    or len(self.words)!=end
                    or any(x is not None for x in (self.controller_reinit,self.controller_close,self.focus_reentry,
                                                   getattr(self,'iris_reentry',None)))):
                raise UnsupportedDevice('Declared passive iris extra-option word budget or value changed')
            option=deepcopy(self.post_complete_option)
            option['followup']['word_indices'].append(len(self.words))
            return option
        if word != 0x7c80 or self.post_complete_option is not None:
            raise UnsupportedDevice('Completed iris permits only one declared passive7C80 option word')
        cleanup = self._completed_post_projection(core)
        if len(self.words) != cleanup + 1 or self.registers.get(0x7c00) != 0:
            raise UnsupportedDevice('Passive completed-iris option live bank differs from actual cleanup')
        return dict(state='retained', owner=core, word_index=len(self.words),
                    cleanup_index=cleanup, word=word, tick=self.board.virtual_ticks,
                    prior_control=0, responses=0)

    def arm_passive_iris_options(self, profile):
        """Declare two extra nonstrobe words after the original once-only option.

        A17338/A17260(0,1) can repeat during preview initialization. Only the
        actual wire write is retained; stock owns its following A16D0C call.
        This deliberately changes the host fixture profile, never guest RAM.
        """
        from . import boot
        options=getattr(self.board,'_factory_options',None)
        if (type(profile) is not str or profile not in POST_COMPLETE_REPEAT_BASES
                or profile == PREVIEW_IRIS_RESPONSE_PROFILE
                or self.continuation_profile!=POST_COMPLETE_REPEAT_BASES.get(profile)
                or type(options) is not dict
                or options.get('lens_response_profile')!=HOMING_PROFILE
                or options.get('lens_continuation_profile')!=self.continuation_profile
                or type(options.get('lens_response_ticks')) is not int
                or options['lens_response_ticks']!=self.response_ticks
                or getattr(self.board,'failure',None) is not None or self.board.scheduled
                or [d for d in self.board.devices if type(d) is LensHomingFixture]!=[self]
                or boot.LENS_CONTINUATION_PROFILES not in (_SINGLE_CONTINUATION_PROFILES,_PASSIVE_CONTINUATION_PROFILES,CONTINUATION_PROFILES)
                or any(x is not None for x in (self.controller_reinit,self.controller_close,self.focus_reentry,
                                               getattr(self,'iris_reentry',None)))
                or type(self.post_complete_option) is not dict):
            raise UnsupportedDevice('Passive iris repeat declaration requires the original completed once-only factory profile')
        option=self.post_complete_option;owner=option.get('owner')
        if type(owner) is not int or owner not in (0,1):
            raise UnsupportedDevice('Passive iris repeat declaration lacks its original typed owner')
        anchor=self._controller_anchor(owner);tick=self.board.virtual_ticks
        if (type(tick) is not int or not option['tick']<=tick<1<<64
                or len(self.words)!=anchor or anchor+POST_COMPLETE_REPEAT_LIMIT>self.WORD_LIMIT
                or self.registers.get(0x7c00)!=0x80):
            raise UnsupportedDevice('Passive iris repeat declaration requires an untouched first option and bounded time/words')
        replacement=deepcopy(option)
        replacement['followup']=dict(profile=profile,original_profile=self.continuation_profile,owner=owner,armed_tick=tick,
                                     original_option=deepcopy(option),word_indices=[])
        # Reconstruction inputs change together, only after every preflight.
        self.post_complete_option=replacement;self.continuation_profile=profile
        self.board._factory_options=dict(options,lens_continuation_profile=profile)
        boot.LENS_CONTINUATION_PROFILES=CONTINUATION_PROFILES
        boot.LensHomingFixture=LensHomingFixture
        self.board.record('Declared passive iris option followup armed',profile=profile,owner=owner,
                          armed_tick=tick,extra_word_limit=POST_COMPLETE_REPEAT_LIMIT,
                          limits='Exact7C80 only; no IRQ, timing response, motion, counter, GPIO or guest completion')
        return deepcopy(replacement['followup'])

    def _validate_passive_iris_options(self, core):
        option=self.post_complete_option;marker=option.get('followup') if type(option) is dict else None
        options=getattr(self.board,'_factory_options',None)
        keys={'profile','original_profile','owner','armed_tick','original_option','word_indices'}
        if self.continuation_profile == PREVIEW_IRIS_RESPONSE_PROFILE:keys.add('command')
        if (self.continuation_profile not in POST_COMPLETE_REPEAT_BASES or type(core) is not int
                or type(marker) is not dict or set(marker)!=keys
                or marker.get('profile')!=self.continuation_profile
                or marker.get('original_profile')!=POST_COMPLETE_REPEAT_BASES[self.continuation_profile]
                or type(marker.get('owner')) is not int or marker['owner']!=core
                or type(marker.get('armed_tick')) is not int
                or type(marker.get('original_option')) is not dict
                or {k:v for k,v in option.items() if k!='followup'}!=marker['original_option']
                or type(marker.get('word_indices')) is not list
                or len(marker['word_indices'])>POST_COMPLETE_REPEAT_LIMIT
                or type(options) is not dict
                or options.get('lens_continuation_profile')!=self.continuation_profile
                or options.get('lens_response_profile')!=HOMING_PROFILE
                or type(options.get('lens_response_ticks')) is not int
                or options['lens_response_ticks']!=self.response_ticks):
            raise UnsupportedDevice('Passive iris extra-option declaration or original ledger changed')
        view=copy(self);view.post_complete_option=marker['original_option']
        anchor=view._controller_anchor(core)
        expected=list(range(anchor,anchor+len(marker['word_indices'])))
        if self.continuation_profile == PREVIEW_IRIS_RESPONSE_PROFILE:
            command=marker['command']
            self._validate_preview_iris_command(core, command, anchor, marker)
            if command['state']=='complete' and len(expected)==2:expected[1]+=len(POST_IRIS_WORDS)
        if (not marker['original_option']['tick']<=marker['armed_tick']<=self.board.virtual_ticks
                or any(type(i) is not int for i in marker['word_indices'])
                or marker['word_indices']!=expected
                or any(i>=len(self.words) for i in expected)
                or any(e['cpu']!=core or e['word']!=0x7c80 or e['tick']<marker['armed_tick']
                       for e in (self.words[i] for i in expected))
                or len(self.words)==anchor+len(marker['word_indices']) and self.registers.get(0x7c00)!=0x80):
            raise UnsupportedDevice('Passive iris extra-option owner/order/wire projection changed')
        return marker

    def arm_preview_iris_response(self, profile):
        """One exact A174E0(0) Q0/rate20 response after preview option1.

        The unchanged driver registers A16F80 through A16F18. Only physical
        IRQ12 is supplied; A179D4/A178A4/A17338 own cleanup and client calls.
        """
        from . import boot
        option=self.post_complete_option
        owner=option.get('owner') if type(option) is dict else None
        if (profile!=PREVIEW_IRIS_RESPONSE_PROFILE
                or self.continuation_profile!=POST_COMPLETE_REPEAT_FOCUS_PROFILE
                or getattr(self.board,'failure',None) is not None or self.board.scheduled
                or [d for d in self.board.devices if type(d) is LensHomingFixture]!=[self]
                or boot.LENS_CONTINUATION_PROFILES not in (_PASSIVE_CONTINUATION_PROFILES,CONTINUATION_PROFILES)
                or any(x is not None for x in (self.controller_reinit,self.controller_close,
                                               self.focus_reentry,getattr(self,'iris_reentry',None)))):
            raise UnsupportedDevice('Preview iris response requires its explicitly armed passive focus-compatible prefix')
        marker=self._validate_passive_iris_options(owner)
        if (len(marker['word_indices'])>1 or len(self.words)!=option['word_index']+1+len(marker['word_indices'])
                or self.registers.get(0x7c00)!=0x80
                or type(self.board.virtual_ticks) is not int
                or not marker['armed_tick']<=self.board.virtual_ticks<1<<64
                or len(self.words)+len(POST_IRIS_WORDS)+2>self.WORD_LIMIT):
            raise UnsupportedDevice('Preview iris response must precede its whole bounded Q0 command')
        replacement=deepcopy(option);followup=replacement['followup']
        followup['profile']=profile
        followup['command']=dict(profile=profile,armed_tick=self.board.virtual_ticks,
            state='initial',owner=owner,word_indices=[],responses=0)
        self.post_complete_option=replacement;self.continuation_profile=profile
        self.board._factory_options=dict(self.board._factory_options,lens_continuation_profile=profile)
        boot.LENS_CONTINUATION_PROFILES=CONTINUATION_PROFILES;boot.LensHomingFixture=LensHomingFixture
        self.board.record('Declared preview iris Q0 response armed',profile=profile,owner=owner,
                          limits='One exact whole command and physical IRQ12; no motion/count/GPIO/RAM or software completion')
        return deepcopy(followup['command'])

    def _validate_preview_iris_command(self, core, command, anchor, marker):
        if (type(command) is not dict or command.get('profile')!=PREVIEW_IRIS_RESPONSE_PROFILE
                or type(command.get('owner')) is not int or command['owner']!=core
                or type(command.get('armed_tick')) is not int
                or not marker['armed_tick']<=command['armed_tick']<=self.board.virtual_ticks
                or command.get('state') not in ('initial','collecting','pending-response','awaiting-cleanup','complete')
                or type(command.get('word_indices')) is not list
                or type(command.get('responses')) is not int):
            raise UnsupportedDevice('Preview iris declared command identity/clock changed')
        indices=command['word_indices'];state=command['state']
        keys={'profile','armed_tick','state','owner','word_indices','responses'}
        if state in ('pending-response','awaiting-cleanup','complete'):
            keys|={'configuration','requested_tick','due_tick'}
        if state in ('awaiting-cleanup','complete'):keys.add('delivery_tick')
        if state=='complete':keys.add('cleanup_index')
        if set(command)!=keys or command['responses']!=(1 if state in ('awaiting-cleanup','complete') else 0):
            raise UnsupportedDevice('Preview iris command state/schema or response count changed')
        if state=='initial':
            if indices or len(marker['word_indices'])>1 or len(self.words)!=anchor+len(marker['word_indices']):
                raise UnsupportedDevice('Preview iris command must follow its first actual extra option')
            return
        count=len(indices)
        if (not marker['word_indices'] or marker['word_indices'][0]!=anchor
                or any(type(i) is not int for i in indices)
                or indices!=list(range(anchor,anchor+count))
                or not 2<=count<=len(POST_IRIS_WORDS)
                or (state=='collecting')!=(count<len(POST_IRIS_WORDS))
                or indices[-1]>=len(self.words)):
            raise UnsupportedDevice('Preview iris command requires its bounded ordered whole tail')
        events=[self.words[i] for i in indices]
        if (tuple(e['word'] for e in events)!=POST_IRIS_WORDS[:count]
                or any(e['cpu']!=core for e in events)
                or any(e['tick']<command['armed_tick'] for e in events[1:])):
            raise UnsupportedDevice('Preview iris command wire/owner differs from A174E0(0)')
        end=anchor+count
        if state=='complete':
            if (type(command['cleanup_index']) is not int or command['cleanup_index']!=end
                    or end>=len(self.words) or self.words[end]['cpu']!=core
                    or self.words[end]['word']!=0x7c00
                    or self.words[end]['tick']<command['delivery_tick']):
                raise UnsupportedDevice('Preview iris response requires its actual same-owner7C00 cleanup')
            end+=1
            if len(marker['word_indices'])==2:end+=1
        if len(self.words)<end or state!='complete' and len(self.words)!=end:
            raise UnsupportedDevice('Preview iris command admits no extra or interleaved wire writes')
        if state!='collecting':
            view=copy(self);view.post_iris=dict(command,state='awaiting-cleanup' if state=='complete' else state)
            view.registers=dict(self.registers)
            if state=='complete':
                view.registers={e['word']&0xfc00:e['word']&0x3ff for e in self.words[:anchor+count]}
            view._validate_post_iris()

    def _preview_iris_word(self, core, word, prospective):
        marker=self._validate_passive_iris_options(core);command=marker['command']
        view=copy(self);view.post_iris=command
        result=view._post_iris_word(core,word,prospective)
        if result['state']=='pending-response':self._preview_iris_route(core)
        return result

    def _preview_iris_route(self, owner):
        self._route(12,owner)
        bank=self.board.interrupts.banks[owner]
        config=getattr(bank,'config',None);source=getattr(bank,'source_config',None)
        if (not isinstance(config,Mapping) or type(source) is not int
                or type(config.get(0x830)) is not int or config[0x830]!=12
                or (source>>12)&1!=1):
            raise UnsupportedDevice('Preview iris response requires its programmed physical IRQ12 vector/priority/source')

    def _preview_iris_due(self):
        if self.continuation_profile!=PREVIEW_IRIS_RESPONSE_PROFILE:return None
        marker=self.post_complete_option['followup'];command=marker['command']
        if command['state']!='pending-response' or self.board.virtual_ticks<command['due_tick']:return None
        self._validate_passive_iris_options(command['owner']);self._preview_iris_route(command['owner'])
        return command['owner']

    def _completed_post_projection(self, core):
        """Validate the first completed response independently of later writes."""
        post = self.post_iris
        indices = post.get('word_indices')
        cleanup = post.get('cleanup_index')
        if (post.get('state') != 'complete'
                or type(post.get('owner')) is not int or post['owner'] != core
                or type(post.get('responses')) is not int or post['responses'] != 1
                or type(indices) is not list or len(indices) != len(POST_IRIS_WORDS)
                or any(type(i) is not int or not 0 <= i < len(self.words) for i in indices)
                or indices != list(range(indices[0], indices[0] + len(indices)))
                or type(cleanup) is not int or cleanup != indices[-1] + 1
                or cleanup >= len(self.words)
                or any(type(post.get(key)) is not int
                       for key in ('requested_tick', 'due_tick', 'delivery_tick'))
                or post['due_tick'] != post['requested_tick'] + self.response_ticks
                or not post['due_tick'] <= post['delivery_tick'] <= self.board.virtual_ticks):
            raise UnsupportedDevice('Passive completed-iris option lacks its exact archived response/cleanup')
        self._completed_homing(core)
        events = [self.words[i] for i in indices]
        cleanup_event = self.words[cleanup]
        if (any(type(e) is not dict or type(e.get('cpu')) is not int or e['cpu'] != core
                       or type(e.get('word')) is not int or type(e.get('tick')) is not int
                       or not 0 <= e['tick'] <= self.board.virtual_ticks for e in events)
                or tuple(e['word'] for e in events) != POST_IRIS_WORDS
                or any(a['tick'] > b['tick'] for a, b in zip(events, events[1:]))
                or events[-1]['tick'] != post['requested_tick']
                or type(post.get('configuration')) is not dict
                or any(type(a) is not int or type(v) is not int for a, v in post['configuration'].items())
                or post['configuration'] != self._axis_configuration('iris', POST_IRIS_WORDS)
                or type(cleanup_event) is not dict
                or type(cleanup_event.get('cpu')) is not int
                or type(cleanup_event.get('tick')) is not int
                or not post['delivery_tick'] <= cleanup_event['tick'] <= self.board.virtual_ticks
                or cleanup_event != dict(cpu=core, word=0x7c00, tick=cleanup_event['tick'])):
            raise UnsupportedDevice('Passive completed-iris option archived words/configuration changed')
        projection, previous_tick = {}, 0
        for event in self.words:
            if (type(event) is not dict or type(event.get('cpu')) is not int or event['cpu'] not in (0, 1)
                    or type(event.get('word')) is not int or not 0 <= event['word'] <= 0xffff
                    or type(event.get('tick')) is not int
                    or not previous_tick <= event['tick'] <= self.board.virtual_ticks):
                raise UnsupportedDevice('Passive completed-iris option wire projection changed')
            projection[event['word'] & 0xfc00] = event['word'] & 0x3ff
            previous_tick = event['tick']
        if (any(type(a) is not int or type(v) is not int for a, v in self.registers.items())
                or projection != self.registers):
            raise UnsupportedDevice('Passive completed-iris option live bank differs from actual cleanup')
        # Historical cold axis tails and later focus words must remain exact;
        # an independently changed retained bank cannot recreate their archive.
        for axis in COMMANDS:
            sequence = COMMANDS[axis][0][1]
            end = INITIAL_INDICES[axis]
            initial = self.words[end-len(sequence)+1:end+1]
            if (tuple(e['word'] for e in initial) != sequence
                    or any(e['cpu'] != core for e in initial)):
                raise UnsupportedDevice('Completed lens continuation changed its initial axis archive')
        history = self.words[INITIAL_INDICES['iris']+1:indices[0]]
        expected = []
        for spec in FOCUS_COMMANDS[1:]:
            expected.extend(spec[1])
            if spec[4] == 8: expected.append(0xd801)
        expected.extend(CLEANUP['focus'])
        focus = [e['word'] for e in history if e['word'] >> 14 in (0, 3)]
        iris = [e['word'] for e in history if e['word'] >> 14 == 1]
        if (focus != expected or not iris or iris[0] != 0x7c00
                or len(iris) < 2 or any(w != 0x7c80 for w in iris[1:])
                or any(e['word'] >> 14 == 2 or e['cpu'] != core for e in history)):
            raise UnsupportedDevice('Completed lens continuation changed its cold homing/cleanup archive')
        return cleanup

    def _controller_anchor(self, core):
        """The archived first response and optional passive word own this wire."""
        cleanup = self._completed_post_projection(core)
        anchor = cleanup + 1
        if self.continuation_profile==IRIS_OPTION01_PROFILE:
            options=getattr(self,'option01_words',[])
            if type(options) is not list or len(options)>OPTION01_LIMIT:
                raise UnsupportedDevice('Passive iris option0/1 archive changed')
            for offset,event in enumerate(options):
                index=anchor+offset
                if (type(event) is not dict or set(event)!={'index','cpu','word','tick'}
                        or any(type(v) is not int for v in event.values())
                        or event['index']!=index or event['cpu']!=core
                        or event['word'] not in (0x7c00,0x7c80)
                        or index>=len(self.words)
                        or self.words[index]!=dict(cpu=core,word=event['word'],tick=event['tick'])):
                    raise UnsupportedDevice('Passive iris option0/1 owner, word or ordinal changed')
            return anchor+len(options)
        option = self.post_complete_option
        followup=option.get('followup') if type(option) is dict else None
        if followup is not None:option={k:v for k,v in option.items() if k!='followup'}
        if option is not None:
            if (type(option) is not dict or set(option) != {
                    'state', 'owner', 'word_index', 'cleanup_index', 'word', 'tick', 'prior_control', 'responses'}
                    or any(type(option.get(key)) is not int for key in (
                        'owner', 'word_index', 'cleanup_index', 'word', 'tick', 'prior_control', 'responses'))
                    or option != dict(state='retained', owner=core, word_index=anchor,
                                      cleanup_index=cleanup, word=0x7c80, tick=option['tick'],
                                      prior_control=0, responses=0)
                    or anchor >= len(self.words)
                    or self.words[anchor] != dict(cpu=core, word=0x7c80, tick=option['tick'])):
                raise UnsupportedDevice('Global lens initializer changed its passive option anchor')
            anchor += 1
        if followup is not None:
            marker=self._validate_passive_iris_options(core)
            anchor+=len(marker['word_indices'])
            if marker.get('command',{}).get('state')=='complete':anchor+=len(POST_IRIS_WORDS)
        return anchor

    def _validate_controller_archive(self, core, current, sequence, anchor):
        if (type(current) is not dict or set(current) != {
                'state', 'owner', 'anchor_index', 'word_indices', 'started_tick', 'completed_tick', 'responses'}
                or type(current.get('owner')) is not int or current['owner'] != core
                or type(current.get('anchor_index')) is not int or current['anchor_index'] != anchor
                or type(current.get('responses')) is not int or current['responses'] != 0
                or type(current.get('started_tick')) is not int
                or type(current.get('word_indices')) is not list
                or not 1 <= len(current['word_indices']) <= len(sequence)
                or any(type(i) is not int for i in current['word_indices'])
                or current['word_indices'] != list(range(anchor, anchor + len(current['word_indices'])))
                or current['word_indices'][-1] >= len(self.words)):
            raise UnsupportedDevice('Global lens configuration archive changed')
        events = [self.words[i] for i in current['word_indices']]
        complete = len(events) == len(sequence)
        if (current['state'] != ('complete' if complete else 'collecting')
                or current['started_tick'] != events[0]['tick']
                or (complete and (type(current['completed_tick']) is not int
                                  or current['completed_tick'] != events[-1]['tick']))
                or (not complete and current['completed_tick'] is not None)
                or tuple(e['word'] for e in events) != sequence[:len(events)]
                or any(e['cpu'] != core for e in events)):
            raise UnsupportedDevice('Global lens configuration archived transaction changed')

    def _controller_word(self, core, word, current, sequence, anchor):
        if current is None:
            if len(self.words) != anchor or word != sequence[0]:
                raise UnsupportedDevice('Global lens initializer lacks its immediate completed-cycle anchor')
            current = dict(state='collecting', owner=core, anchor_index=anchor,
                           word_indices=[], started_tick=self.board.virtual_ticks,
                           completed_tick=None, responses=0)
        else:
            self._validate_controller_archive(core, current, sequence, anchor)
            if (current['state'] != 'collecting'
                    or current['word_indices'] != list(range(anchor, len(self.words)))):
                raise UnsupportedDevice('Global lens initializer partial ledger changed or already completed')
        indices = current['word_indices'] + [len(self.words)]
        events = [self.words[i] for i in current['word_indices']]
        events.append(dict(cpu=core, word=word, tick=self.board.virtual_ticks))
        if (tuple(e['word'] for e in events) != sequence[:len(indices)]
                or any(e['cpu'] != core for e in events)
                or any(a['tick'] > b['tick'] for a, b in zip(events, events[1:]))):
            raise UnsupportedDevice('Global lens initializer requires its whole exact ordered same-owner transaction')
        updated = deepcopy(current)
        updated['word_indices'] = indices
        if len(indices) == len(sequence):
            updated.update(state='complete', completed_tick=self.board.virtual_ticks)
        return updated

    def _controller_reinit_word(self, core, word):
        """Retain one exact stock global initializer, without external effects."""
        anchor = self._controller_anchor(core)
        return self._controller_word(core, word, self.controller_reinit, CONTROLLER_REINIT_WORDS, anchor)

    def _controller_close_word(self, core, word):
        """One separate A075B8(3) close after the completed21-word request."""
        anchor = self._controller_anchor(core)
        self._validate_controller_archive(core, self.controller_reinit, CONTROLLER_REINIT_WORDS, anchor)
        if self.controller_reinit['state'] != 'complete':
            raise UnsupportedDevice('Global lens close requires its whole completed21-word initializer')
        anchor += len(CONTROLLER_REINIT_WORDS)
        return self._controller_word(core, word, self.controller_close, CONTROLLER_CLOSE_WORDS, anchor)

    def _focus_reentry_anchor(self, core):
        anchor = self._controller_anchor(core)
        self._validate_controller_archive(core, self.controller_reinit, CONTROLLER_REINIT_WORDS, anchor)
        anchor += len(CONTROLLER_REINIT_WORDS)
        self._validate_controller_archive(core, self.controller_close, CONTROLLER_CLOSE_WORDS, anchor)
        if (self.controller_reinit['state'] != 'complete' or self.controller_close['state'] != 'complete'
                or type(self.coordinate) is not int or self.coordinate != -62
                or type(self.gpio_level) is not int or self.gpio_level != 0):
            raise UnsupportedDevice('Focus reentry requires the unchanged complete cold/21/20 archive')
        return anchor + len(CONTROLLER_CLOSE_WORDS)

    def _focus_reentry_devices(self, level):
        controls = [d for d in self.board.devices if type(d) is BootInputs]
        pulses = [d for d in self.board.devices if type(d) is PulseOutputs]
        if (len(controls) != 1 or len(pulses) != 1
                or pulses[0].counter_input_profile != PulseOutputs.COUNTER_LENS_PROFILE
                or controls[0].gpio_input_pin(0, 0) != level):
            raise UnsupportedDevice('Focus reentry requires its unique unchanged GPIO/counter inputs')
        return controls[0], pulses[0]

    def _focus_pending_archive(self, owner, stage, pending):
        spec = FOCUS_REENTRY_COMMANDS[stage]
        indices = pending.get('word_indices') if type(pending) is dict else None
        if (type(pending) is not dict or pending.get('stage') != stage
                or type(pending.get('stage')) is not int or pending.get('phase') != spec[0]
                or type(pending.get('owner')) is not int or pending['owner'] != owner
                or type(indices) is not list or len(indices) != len(spec[1])
                or any(type(i) is not int or not 0 <= i < len(self.words) for i in indices)
                or indices != list(range(indices[0], indices[0] + len(indices)))
                or any(type(pending.get(k)) is not int for k in ('requested_tick', 'due_tick'))):
            raise UnsupportedDevice('Focus reentry request archive changed')
        events = [self.words[i] for i in indices]
        if (tuple(e['word'] for e in events) != spec[1]
                or any(e['cpu'] != owner for e in events)
                or events[-1]['tick'] != pending['requested_tick']
                or type(pending.get('configuration')) is not dict
                or any(type(a) is not int or type(v) is not int for a, v in pending['configuration'].items())
                or pending['configuration'] != self._axis_configuration('focus', spec[1])):
            raise UnsupportedDevice('Focus reentry exact request/configuration changed')
        counters = pending.get('counters')
        if spec[2]:
            if (type(counters) is not dict or set(counters) != {0, 4}
                    or any(type(v) is not tuple or len(v) != 2
                           or any(type(n) is not int for n in v) or v[0] < 1 for v in counters.values())):
                raise UnsupportedDevice('Focus reentry counter archive changed')
        elif counters is not None:
            raise UnsupportedDevice('Focus reentry zero-quantity phase must not supply counters')
        stopped = pending['state'] in ('pending-stop-response', 'completed') and spec[4] == 8
        base_tick = pending['requested_tick']
        if stopped:
            index = pending.get('stop_index')
            if (type(index) is not int or index != indices[-1] + 1 or index >= len(self.words)
                    or type(pending.get('stop_tick')) is not int
                    or self.words[index] != dict(cpu=owner, word=0xd801, tick=pending['stop_tick'])
                    or not pending['requested_tick'] <= pending['stop_tick'] <= self.board.virtual_ticks):
                raise UnsupportedDevice('Focus reentry search requires its actual ordered stop word')
            base_tick = pending['stop_tick']
        if pending['due_tick'] != base_tick + self.response_ticks:
            raise UnsupportedDevice('Focus reentry response timing changed')
        self._focus_delivery_archive(stage, pending)
        return spec

    def _focus_delivery_archive(self, stage, pending):
        spec = FOCUS_REENTRY_COMMANDS[stage]
        delivered = pending.get('deliveries')
        state = pending.get('state')
        count = 0 if state == 'pending-input' else 2 if state == 'completed' and spec[4] == 8 else 1
        if type(delivered) is not list or len(delivered) != count:
            raise UnsupportedDevice('Focus reentry external response archive changed')
        after = FOCUS_REENTRY_STARTS[stage] + (-spec[2] if spec[3] else spec[2])
        for i, event in enumerate(delivered):
            if (type(event) is not dict or set(event) != {'phase','tick','irq','cpu','edges4','edges0','coordinate','gpio'}
                    or any(type(event.get(k)) is not int for k in ('tick','irq','cpu','edges4','edges0','coordinate','gpio'))
                    or not (pending['requested_tick']+self.response_ticks if i == 0 else pending['stop_tick']+self.response_ticks) <= event['tick'] <= self.board.virtual_ticks
                    or event != dict(phase=spec[0], tick=event['tick'], irq=spec[4] if i == 0 else 14,
                                     cpu=pending['owner'], edges4=spec[2] if i == 0 else 0,
                                     edges0=spec[2]//4 if i == 0 else 0, coordinate=after, gpio=int(after>=8))):
                raise UnsupportedDevice('Focus reentry physical input archive changed')
        if spec[2]:
            expected = spec[2] if count else 0
            if (pending['counters'][4][1] != expected or pending['counters'][0][1] != expected//4):
                raise UnsupportedDevice('Focus reentry counter quantity archive changed')
        if spec[4] == 8 and state in ('pending-stop-response','completed') and pending['stop_tick'] < delivered[0]['tick']:
            raise UnsupportedDevice('Focus reentry stop precedes its GPIO input')

    def _validate_focus_reentry(self, current, archive_end=None):
        if archive_end is None and self._continuation_profile() == IRIS_REENTRY_PROFILE:
            iris = getattr(self, 'iris_reentry', None)
            if type(iris) is dict:
                archive_end = iris.get('anchor_index')
        if archive_end is not None:
            if (self._continuation_profile() != IRIS_REENTRY_PROFILE
                    or type(archive_end) is not int or not 0 <= archive_end <= len(self.words)
                    or type(current) is not dict or current.get('pending') is not None
                    or current.get('next_command') != len(FOCUS_REENTRY_COMMANDS)
                    or current.get('cleanup') != len(FOCUS_REENTRY_CLEANUP)):
                raise UnsupportedDevice('Iris reentry requires a complete bounded focus archive')
        if (self._continuation_profile() not in (FOCUS_REENTRY_PROFILE, IRIS_REENTRY_PROFILE)
                or type(current) is not dict or set(current) != {
                'owner', 'anchor_index', 'next_command', 'buffer', 'pending', 'cleanup',
                'responses', 'coordinate', 'gpio_level', 'completed', 'deliveries'}
                or type(current.get('owner')) is not int or current['owner'] not in (0, 1)
                or any(type(current.get(k)) is not int for k in (
                    'anchor_index', 'next_command', 'cleanup', 'responses', 'coordinate', 'gpio_level'))
                or not 0 <= current['next_command'] <= len(FOCUS_REENTRY_COMMANDS)
                or current['responses'] != current['next_command']
                or not 0 <= current['cleanup'] <= len(FOCUS_REENTRY_CLEANUP)
                or type(current['buffer']) is not list or type(current['completed']) is not list
                or len(current['completed']) != current['next_command']
                or type(current['deliveries']) is not list
                or current['anchor_index'] != self._focus_reentry_anchor(current['owner'])):
            raise UnsupportedDevice('Focus reentry generation ledger changed')
        expected, deliveries = [], []
        for stage, done in enumerate(current['completed']):
            spec = self._focus_pending_archive(current['owner'], stage, done)
            if done.get('state') != 'completed':
                raise UnsupportedDevice('Focus reentry completed response archive changed')
            if done['word_indices'][0] != current['anchor_index'] + len(expected):
                raise UnsupportedDevice('Focus reentry completed command ordinal changed')
            expected.extend(spec[1])
            if spec[4] == 8: expected.append(0xd801)
            deliveries.extend(done.get('deliveries', []))
        stage = current['next_command']
        pending = current['pending']
        after_edge = False
        if pending is not None:
            if stage == len(FOCUS_REENTRY_COMMANDS) or current['buffer'] != [] or current['cleanup'] != 0:
                raise UnsupportedDevice('Focus reentry pending phase order changed')
            spec = self._focus_pending_archive(current['owner'], stage, pending)
            if pending.get('state') not in ('pending-input', 'awaiting-stop-word', 'pending-stop-response'):
                raise UnsupportedDevice('Focus reentry pending state changed')
            if pending['word_indices'][0] != current['anchor_index'] + len(expected):
                raise UnsupportedDevice('Focus reentry pending command ordinal changed')
            expected.extend(spec[1])
            if pending['state'] == 'pending-stop-response': expected.append(0xd801)
            after_edge = pending['state'] != 'pending-input'
            deliveries.extend(pending.get('deliveries', []))
            if (pending['configuration'] != self._axis_configuration('focus', spec[1])
                    or any(self.registers.get(a) != v for a, v in pending['configuration'].items())):
                raise UnsupportedDevice('Focus reentry pending register bank changed')
            _, pulses = self._focus_reentry_devices(current['gpio_level'])
            if spec[2] and self._counter_state(pulses) != pending['counters']:
                raise UnsupportedDevice('Focus reentry live counters changed outside declared input')
        elif stage < len(FOCUS_REENTRY_COMMANDS):
            if current['cleanup'] != 0 or any(type(i) is not int for i in current['buffer']):
                raise UnsupportedDevice('Focus reentry partial command ledger changed')
            prefix = FOCUS_REENTRY_COMMANDS[stage][1][:len(current['buffer'])]
            if len(current['buffer']) >= len(FOCUS_REENTRY_COMMANDS[stage][1]):
                raise UnsupportedDevice('Focus reentry incomplete strobe ledger changed')
            expected.extend(prefix)
        else:
            if current['buffer'] != []: raise UnsupportedDevice('Focus reentry cleanup has a partial command')
            expected.extend(FOCUS_REENTRY_CLEANUP[:current['cleanup']])
        events = self.words[current['anchor_index']:archive_end]
        if (tuple(e['word'] for e in events) != tuple(expected)
                or any(e['cpu'] != current['owner'] for e in events)
                or (current['buffer'] and current['buffer'] != list(range(
                    len(self.words)-len(current['buffer']), len(self.words))))
                or deliveries != current['deliveries']):
            raise UnsupportedDevice('Focus reentry ordered generation archive changed')
        coordinate = 230 if stage == len(FOCUS_REENTRY_COMMANDS) else FOCUS_REENTRY_STARTS[stage]
        if after_edge:
            spec = FOCUS_REENTRY_COMMANDS[stage]
            coordinate += -spec[2] if spec[3] else spec[2]
        if current['coordinate'] != coordinate or current['gpio_level'] != int(coordinate >= 8):
            raise UnsupportedDevice('Focus reentry coordinate/threshold ledger changed')
        self._focus_reentry_devices(current['gpio_level'])

    def _focus_reentry_word(self, core, word, prospective):
        current = deepcopy(self.focus_reentry)
        if current is None:
            anchor = self._focus_reentry_anchor(core)
            if len(self.words) != anchor or word != FOCUS_REENTRY_COMMANDS[0][1][0]:
                raise UnsupportedDevice('Focus reentry requires its immediate complete21/20 anchor')
            current = dict(owner=core, anchor_index=anchor, next_command=0, buffer=[], pending=None,
                           cleanup=0, responses=0, coordinate=-62, gpio_level=0, completed=[], deliveries=[])
        self._validate_focus_reentry(current)
        if core != current['owner']:
            raise UnsupportedDevice('Focus reentry completed word changed owner')
        pending = current['pending']
        if pending is not None:
            if pending['state'] != 'awaiting-stop-word' or word != 0xd801:
                raise UnsupportedDevice('Focus reentry requires its ordered physical input then actual stop')
            pending.update(state='pending-stop-response', stop_index=len(self.words),
                           stop_tick=self.board.virtual_ticks, due_tick=self.board.virtual_ticks+self.response_ticks)
            return current
        stage = current['next_command']
        if stage == len(FOCUS_REENTRY_COMMANDS):
            if (current['cleanup'] >= len(FOCUS_REENTRY_CLEANUP)
                    or word != FOCUS_REENTRY_CLEANUP[current['cleanup']]):
                raise UnsupportedDevice('Focus reentry permits only its one exact cleanup')
            current['cleanup'] += 1
            return current
        spec = FOCUS_REENTRY_COMMANDS[stage]
        indices = current['buffer'] + [len(self.words)]
        if word != spec[1][len(indices)-1]:
            raise UnsupportedDevice('Focus reentry requires its whole exact ordered request')
        current['buffer'] = indices
        if len(indices) == len(spec[1]):
            configuration = self._axis_configuration('focus', spec[1])
            if any(prospective.get(a) != v for a, v in configuration.items()):
                raise UnsupportedDevice('Focus reentry whole request retained bank changed')
            _, pulses = self._focus_reentry_devices(current['gpio_level'])
            counters = self._counter_state(pulses) if spec[2] else None
            if counters is not None and any(value != 0 for generation, value in counters.values()):
                raise UnsupportedDevice('Focus reentry finite input requires stock reset counters')
            current['buffer'] = []
            current['pending'] = dict(stage=stage, phase=spec[0], owner=core, word_indices=indices,
                requested_tick=self.board.virtual_ticks, due_tick=self.board.virtual_ticks+self.response_ticks,
                state='pending-input', configuration=configuration, counters=counters, deliveries=[])
            self.board.record('Declared focus reentry transaction retained', profile=FOCUS_REENTRY_PROFILE,
                              phase=spec[0], owner=core, word_indices=indices)
        return current

    def _focus_reentry_due(self):
        current = self.focus_reentry
        if current is None: return None
        pending = current['pending']
        if pending is None or pending['state'] == 'awaiting-stop-word': return None
        if self.board.virtual_ticks < pending['due_tick']: return None
        self._validate_focus_reentry(current)
        spec = FOCUS_REENTRY_COMMANDS[pending['stage']]
        irq = 14 if pending['state'] == 'pending-stop-response' else spec[4]
        self._route(irq, pending['owner'])
        return spec, irq

    def _deliver_focus_reentry(self, spec, irq):
        current = self.focus_reentry
        pending = current['pending']
        controls, pulses = self._focus_reentry_devices(current['gpio_level'])
        edges = spec[2] if pending['state'] == 'pending-input' else 0
        if edges:
            pulses.add_counter_edges(4, edges, source=PulseOutputs.COUNTER_LENS_PROFILE)
            pulses.add_counter_edges(0, edges//4, source=PulseOutputs.COUNTER_LENS_PROFILE)
            current['coordinate'] += -edges if spec[3] else edges
            pending['counters'] = self._counter_state(pulses)
        level = int(current['coordinate'] >= 8)
        if level != current['gpio_level']:
            controls.set_gpio_input_pin(0, 0, level, source=FOCUS_REENTRY_PROFILE)
            current['gpio_level'] = level
        if irq == 8:
            pending['state'] = 'awaiting-stop-word'
        delivery = dict(phase=spec[0], tick=self.board.virtual_ticks, irq=irq, cpu=pending['owner'],
                        edges4=edges, edges0=edges//4, coordinate=current['coordinate'], gpio=current['gpio_level'])
        pending['deliveries'].append(delivery)
        current['deliveries'].append(deepcopy(delivery))
        if irq != 8:
            pending['state'] = 'completed'
            current['completed'].append(pending)
            current['pending'] = None
            current['next_command'] += 1
            current['responses'] += 1
        self.board.queue_irq(delivery['cpu'], irq)
        self.board.record('Declared focus reentry external input', profile=FOCUS_REENTRY_PROFILE, **delivery,
                          limits='Named unmeasured lattice only; stock ISR/queues/callback own completion')

    def _iris_reentry_anchor(self):
        focus = self.focus_reentry
        if type(focus) is not dict or type(focus.get('anchor_index')) is not int:
            raise UnsupportedDevice('Iris reentry lacks its completed focus lifetime')
        end = focus['anchor_index'] + sum(len(s[1]) + int(s[4] == 8) for s in FOCUS_REENTRY_COMMANDS)
        end += len(FOCUS_REENTRY_CLEANUP)
        self._validate_focus_reentry(focus, archive_end=end)
        return end

    def _validate_iris_reentry(self, current):
        keys = {'state', 'owner', 'anchor_index', 'word_indices', 'configuration',
                'requested_tick', 'due_tick', 'delivery_tick', 'responses', 'cleanup_index'}
        if (self._continuation_profile() != IRIS_REENTRY_PROFILE
                or type(current) is not dict or set(current) != keys
                or type(current['owner']) is not int or current['owner'] not in (0, 1)
                or current['owner'] != self.focus_reentry.get('owner')
                or type(current['anchor_index']) is not int
                or current['anchor_index'] != self._iris_reentry_anchor()
                or type(current['word_indices']) is not list
                or not 0 < len(current['word_indices']) <= len(IRIS_REENTRY_WORDS)
                or any(type(i) is not int for i in current['word_indices'])
                or current['word_indices'] != list(range(current['anchor_index'],
                    current['anchor_index'] + len(current['word_indices'])))
                or current['word_indices'][-1] >= len(self.words)
                or type(current['responses']) is not int):
            raise UnsupportedDevice('Iris reentry typed generation archive changed')
        events = [self.words[i] for i in current['word_indices']]
        if (tuple(e['word'] for e in events) != IRIS_REENTRY_WORDS[:len(events)]
                or any(e['cpu'] != current['owner'] for e in events)):
            raise UnsupportedDevice('Iris reentry ordered request archive changed')
        end = current['word_indices'][-1] + 1
        state = current['state']
        if len(events) < len(IRIS_REENTRY_WORDS):
            if (state != 'collecting' or current['responses'] != 0
                    or any(current[k] is not None for k in keys - {
                        'state', 'owner', 'anchor_index', 'word_indices', 'responses'})):
                raise UnsupportedDevice('Iris reentry partial request changed')
        else:
            configuration = self._axis_configuration('iris', IRIS_REENTRY_WORDS)
            if (state not in ('pending-response', 'awaiting-cleanup', 'complete')
                    or type(current['configuration']) is not dict
                    or any(type(a) is not int or type(v) is not int
                           for a, v in current['configuration'].items())
                    or current['configuration'] != configuration
                    or type(current['requested_tick']) is not int
                    or current['requested_tick'] != events[-1]['tick']
                    or type(current['due_tick']) is not int
                    or current['due_tick'] != current['requested_tick'] + self.response_ticks):
                raise UnsupportedDevice('Iris reentry complete configuration/timing changed')
            if state == 'pending-response':
                if current['responses'] != 0 or current['delivery_tick'] is not None:
                    raise UnsupportedDevice('Iris reentry pending response changed')
            elif (current['responses'] != 1 or type(current['delivery_tick']) is not int
                    or not current['due_tick'] <= current['delivery_tick'] <= self.board.virtual_ticks):
                raise UnsupportedDevice('Iris reentry response archive changed')
            if state == 'complete':
                if (type(current['cleanup_index']) is not int or current['cleanup_index'] != end
                        or end >= len(self.words)
                        or self.words[end]['cpu'] != current['owner']
                        or self.words[end]['word'] != 0x7c00
                        or self.words[end]['tick'] < current['delivery_tick']):
                    raise UnsupportedDevice('Iris reentry lacks its actual same-owner cleanup')
                configuration[0x7c00] = 0
                end += 1
                if self.continuation_profile==IRIS_OPTION01_PROFILE:
                    options=getattr(self,'iris_option01_words',[])
                    if type(options) is not list or len(options)>OPTION01_LIMIT:
                        raise UnsupportedDevice('Reentered iris passive option archive changed')
                    for offset,event in enumerate(options):
                        index=end+offset
                        if (type(event) is not dict or set(event)!={'index','cpu','word','tick'}
                                or any(type(v) is not int for v in event.values())
                                or event['index']!=index or event['cpu']!=current['owner']
                                or event['word'] not in (0x7c00,0x7c80)
                                or index>=len(self.words)
                                or self.words[index]!=dict(cpu=event['cpu'],word=event['word'],tick=event['tick'])):
                            raise UnsupportedDevice('Reentered iris passive option owner, word or ordinal changed')
                        configuration[0x7c00]=event['word']&0x3ff
                    end+=len(options)
            elif current['cleanup_index'] is not None:
                raise UnsupportedDevice('Iris reentry cleanup precedes its response')
            if any(self.registers.get(a) != v for a, v in configuration.items()):
                raise UnsupportedDevice('Iris reentry retained axis bank changed')
        if len(self.words) != end:
            raise UnsupportedDevice('Iris reentry permits only its bounded whole lifetime')

    def _iris_reentry_word(self, core, word, prospective):
        current = deepcopy(getattr(self, 'iris_reentry', None))
        if current is None:
            anchor = self._iris_reentry_anchor()
            if len(self.words) != anchor or core != self.focus_reentry['owner'] or word != IRIS_REENTRY_WORDS[0]:
                raise UnsupportedDevice('Iris reentry requires its immediate same-owner focus-completion anchor')
            current = dict(state='collecting', owner=core, anchor_index=anchor, word_indices=[],
                           configuration=None, requested_tick=None, due_tick=None,
                           delivery_tick=None, responses=0, cleanup_index=None)
        else:
            self._validate_iris_reentry(current)
        if core != current['owner']:
            raise UnsupportedDevice('Iris reentry completed word changed owner')
        if current['state'] == 'collecting':
            index = len(current['word_indices'])
            if word != IRIS_REENTRY_WORDS[index]:
                raise UnsupportedDevice('Iris reentry requires its whole exact ordered request')
            current['word_indices'].append(len(self.words))
            if index + 1 == len(IRIS_REENTRY_WORDS):
                configuration = self._axis_configuration('iris', IRIS_REENTRY_WORDS)
                if any(prospective.get(a) != v for a, v in configuration.items()):
                    raise UnsupportedDevice('Iris reentry strobe differs from its retained configuration')
                self._route(12, core)
                current.update(state='pending-response', configuration=configuration,
                    requested_tick=self.board.virtual_ticks, due_tick=self.board.virtual_ticks+self.response_ticks)
        elif current['state'] == 'awaiting-cleanup' and word == 0x7c00:
            current.update(state='complete', cleanup_index=len(self.words))
        else:
            raise UnsupportedDevice('Iris reentry permits only its one response and actual7C00 cleanup')
        return current

    def _iris_reentry_due(self):
        current = getattr(self, 'iris_reentry', None)
        if current is None: return None
        if current['state'] != 'pending-response' or self.board.virtual_ticks < current['due_tick']:
            return None
        self._validate_iris_reentry(current)
        self._route(12, current['owner'])
        return current['owner']

    def _validate(self, axis, pending):
        if (type(pending) is not dict or type(pending.get('stage')) is not int
                or pending['stage'] != self.next_command[axis]
                or not 0 <= pending['stage'] < len(COMMANDS[axis])):
            raise UnsupportedDevice('Lens pending command state is invalid')
        phase, sequence, edges, direction, irq, level = COMMANDS[axis][pending['stage']]
        owner = pending.get('owner')
        indices = pending.get('word_indices')
        ticks = pending.get('word_ticks')
        accepted = pending.get('accepted_word_count')
        stop_received = pending.get('state') == 'pending-stop-response'
        if (pending.get('phase') != phase
                or type(owner) is not int or owner not in (0, 1)
                or pending.get('state') not in ('pending-input', 'awaiting-stop-word', 'pending-stop-response')
                or type(pending.get('requested_tick')) is not int or type(pending.get('due_tick')) is not int
                or type(accepted) is not int or accepted < len(sequence)
                or self.word_count < accepted + int(stop_received)
                or type(indices) is not list or len(indices) != len(sequence)
                or any(type(index) is not int for index in indices)
                or indices != sorted(set(indices)) or indices[-1] != accepted - 1
                or any(index < 0 or index >= accepted for index in indices)
                or type(ticks) is not list or len(ticks) != len(sequence)
                or any(type(tick) is not int or not 0 <= tick <= self.board.virtual_ticks for tick in ticks)
                or any(a > b for a, b in zip(ticks, ticks[1:]))
                or ticks[-1] != pending['requested_tick']
                or pending.get('configuration') != self._axis_configuration(axis, sequence)
                or any(self.registers.get(address) != value
                       for address, value in pending['configuration'].items())):
            raise UnsupportedDevice('Lens pending request or retained configuration changed')
        base_tick = pending['requested_tick']
        after_edge = pending['state'] in ('awaiting-stop-word', 'pending-stop-response')
        if pending['state'] == 'pending-stop-response':
            stop_tick = pending.get('stop_tick')
            if (irq != 8 or pending.get('stop_word') != 0xd801
                    or type(stop_tick) is not int
                    or type(pending.get('stop_index')) is not int
                    or not accepted <= pending['stop_index'] < self.word_count
                    or not pending['requested_tick'] <= stop_tick <= self.board.virtual_ticks):
                raise UnsupportedDevice('Lens search response needs its actual stop word')
            base_tick = stop_tick
        if type(pending.get('due_tick')) is not int or pending['due_tick'] != base_tick + self.response_ticks:
            raise UnsupportedDevice('Lens response delay changed')
        if axis == 'focus':
            start = (0, 0, 7, 8, 72, 72, 7)[pending['stage']]
            expected = start + (-edges if direction else edges) if after_edge else start
            expected_level = level if after_edge else int(start >= 8)
            if self.coordinate != expected or self.gpio_level != expected_level:
                raise UnsupportedDevice('Lens virtual coordinate or GPIO threshold changed')
            if irq == 8 and not after_edge and (start + (-edges if direction else edges) >= 8) != bool(level):
                raise UnsupportedDevice('Lens search does not reach its declared threshold')
        _, pulses = self._devices()
        if edges:
            saved_counters = pending.get('counters')
            if (type(saved_counters) is not dict
                    or any(type(generation) is not int or type(value) is not int
                           for generation, value in saved_counters.values())
                    or self._counter_state(pulses) != saved_counters):
                raise UnsupportedDevice('Lens feedback counters changed outside their declared edge')
        elif pending.get('counters') is not None:
            raise UnsupportedDevice('Zero-quantity lens response cannot claim counter progression')

    def _failure(self, error):
        if getattr(self.board, 'failure', None) is None:
            failure = dict(message=str(error), endpoint='SPI2 lens input fixture', profile=HOMING_PROFILE)
            self.board.failure = failure
            self.board.record('Declared lens input unsupported boundary', **failure)

    def tick(self, board):
        if board is not self.board or getattr(board, 'failure', None) is not None:
            return
        try:
            due = self.next_event_tick(board.virtual_ticks)
            if due is None or board.virtual_ticks < due:
                return
            ready = []
            for axis, pending in self.pending.items():
                if pending is None or pending['state'] == 'awaiting-stop-word' or board.virtual_ticks < pending['due_tick']:
                    continue
                self._validate(axis, pending)
                spec = COMMANDS[axis][pending['stage']]
                irq = 14 if pending['state'] == 'pending-stop-response' else spec[4]
                self._route(irq, pending['owner'])
                if irq == 8:
                    next_coordinate = self.coordinate + (-spec[2] if spec[3] else spec[2])
                    if (next_coordinate >= 8) != bool(spec[5]) or spec[5] == self.gpio_level:
                        raise UnsupportedDevice('Lens virtual threshold differs from its declared command')
                ready.append((axis, pending, spec, irq))
            for axis, pending, spec, irq in ready:
                controls, pulses = self._devices()
                edges = spec[2] if pending['state'] == 'pending-input' else 0
                if edges:
                    pulses.add_counter_edges(4, edges, source=PulseOutputs.COUNTER_LENS_PROFILE)
                    pulses.add_counter_edges(0, edges // 4, source=PulseOutputs.COUNTER_LENS_PROFILE)
                    self.coordinate += -edges if spec[3] else edges
                    pending['counters'] = self._counter_state(pulses)
                if irq == 8:
                    controls.set_gpio_input_pin(0, 0, spec[5], source=HOMING_PROFILE)
                    self.gpio_level = spec[5]
                    pending['state'] = 'awaiting-stop-word'
                else:
                    self.responses[axis] += 1
                    self.next_command[axis] += 1
                    self.pending[axis] = None
                board.queue_irq(pending['owner'], irq)
                board.record('Declared lens startup external input', profile=HOMING_PROFILE,
                             axis=axis, phase=spec[0], tick=board.virtual_ticks, irq=irq,
                             cpu=pending['owner'], edges4=edges, edges0=edges // 4,
                             coordinate=self.coordinate, gpio=self.gpio_level,
                             limits='External input only; stock firmware owns callbacks and completion')
        except (UnsupportedDevice, KeyError, TypeError, ValueError, IndexError) as error:
            self._failure(error)

    def next_event_tick(self, now):
        if getattr(self.board, 'failure', None) is not None:
            return None
        try:
            due = [pending['due_tick'] for pending in self.pending.values()
                   if pending is not None and pending['state'] != 'awaiting-stop-word']
            if any(type(tick) is not int for tick in due):
                raise UnsupportedDevice('Lens pending deadline is invalid')
            return min(due) if due else None
        except (UnsupportedDevice, KeyError, TypeError, ValueError) as error:
            self._failure(error)
            return None

    def snapshot(self):
        return dict(name=type(self).__name__, profile=HOMING_PROFILE, response_ticks=self.response_ticks,
                    word_count=self.word_count, next_command=dict(self.next_command),
                    pending={axis: None if item is None else dict(item) for axis, item in self.pending.items()},
                    cleanup=dict(self.cleanup), endpoint_responses=dict(self.responses),
                    coordinate=self.coordinate, gpio_level=self.gpio_level,
                    assumptions=list(ASSUMPTIONS),
                    status='Declared startup inputs only; firmware homing and REC completion remain separate observations')
