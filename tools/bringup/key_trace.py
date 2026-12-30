"""Passive FF80-to-UI event tracing, resolved through checked corpus edges."""
import hashlib

from .locators.remote_menu import checked_gate, checked_keys


def machine_dispatcher(corpus):
    def shape(entry):
        code=corpus.instructions(entry,0x100)
        tables=list(dict.fromkeys(item['value'] for item in corpus.constants(entry,0x100)))
        calls=[ins.address for ins in code if ins.mnemonic=='blx' and ins.op_str=='r3']
        if (len(tables)!=6 or len(calls)!=2
                or not any(ins.mnemonic=='mla' and ins.op_str=='r4, r7, r8, r4' for ins in code)):
            raise ValueError('Unrecognized UI transition-table dispatcher')
        return dict(entry=entry,tables=tables,action=calls[0],
                    instruction_sha256=hashlib.sha256(corpus.read(entry,0x100)).hexdigest()),{}
    try:
        return corpus.verified('ui_dispatch_machine_event',shape)[0]
    except ValueError as direct_error:
        direct_limit=str(direct_error)

    def paired_caller(entry):
        start,end=corpus.function_at(entry)
        if start!=entry or not 0<end-entry<=0x10000:
            raise ValueError('Paired UI event handler lacks a bounded entry range')
        calls={}
        for ins in corpus.instructions(entry,end-entry):
            if ins.mnemonic=='bl':
                calls.setdefault(ins.operands[0].imm,[]).append(ins.address)
        matches=[]
        for target,sites in calls.items():
            try:
                value,_=shape(target)
            except ValueError:
                continue
            value['paired_caller']=dict(name='ui_machine_74_event_dispatch',entry=entry,
                call_sites=sites,instruction_sha256=hashlib.sha256(corpus.read(entry,end-entry)).hexdigest())
            matches.append(value)
        if len(matches)!=1:
            raise ValueError('Paired UI event handler lacks one checked transition-table dispatcher')
        return matches[0],{}
    try:
        return corpus.verified('ui_machine_74_event_dispatch',paired_caller)[0]
    except ValueError as error:
        raise ValueError(direct_limit+'; '+str(error)) from error


def queue_receiver(corpus):
    def receive_probe(wait):
        matches = {}
        for call in corpus.direct_call_sites(wait):
            before = corpus.instructions(call - 0x80, 0x80)
            starts = [i.address for i in before if i.mnemonic == 'push' and 'fp' in i.op_str and 'lr' in i.op_str]
            if not starts:
                continue
            entry = starts[-1]
            code = corpus.instructions(entry, 0x100)
            selectors=[i for i in code if i.address<call and (
                i.mnemonic=='movw' and i.op_str.endswith('#0x109')
                or i.mnemonic=='cmp' and i.op_str=='r3, #0x108')]
            if not selectors:
                continue
            arguments = next((args for pc, target, args in corpus.call_arguments(entry, call-entry+4)
                              if pc == call and target == wait), {})
            if arguments.get('r0') != 1 or not any(i.address == call-4 and i.op_str == 'r2, #0'
                                                   and i.mnemonic == 'mvn' for i in code):
                continue
            returns = [i.address for i in code if i.address > call and i.mnemonic == 'pop' and 'pc' in i.op_str]
            if returns:
                matches[entry] = dict(entry=entry, result=returns[0],
                    instruction_sha256=hashlib.sha256(corpus.read(entry,returns[0]-entry+4)).hexdigest(),
                    selector_instructions=[i.address for i in selectors])
        if len(matches) != 1:
            raise ValueError('Queue wait lacks one checked poll/wait event wrapper')
        return next(iter(matches.values())), dict(wait=wait)
    return corpus.verified('dispatch_receive_message',receive_probe)[0]


def compile_trace(corpus):
    gate = checked_gate(corpus)
    keys = checked_keys(corpus)
    xt30_paths = None
    if corpus.entry.get('id') == 'xt30-201':
        from .locators.xt30_key_trace import locate as locate_xt30_key_trace
        xt30_paths = locate_xt30_key_trace(corpus, gate, keys)
    sites = {gate['handler']: 'key_request', keys['callback']: 'key_names'}

    def edge(name, caller, size):
        calls = {i.operands[0].imm: i.address for offset in range(0, size, 4)
                 for i in corpus.instructions(caller + offset, 4) if i.mnemonic == 'bl'}
        def probe(entry):
            if entry not in calls:
                raise ValueError('Candidate is not called by the checked request path')
            return entry, dict(call=calls[entry])
        if xt30_paths is not None:
            path_targets = dict(
                usb_debug_key_or_command=gate['handler'],
                dcfu_lookup_execution_value=xt30_paths['lookup'],
                dcfu_send_device_notification=xt30_paths['emit'],
                dispatch_device_notification=xt30_paths['dispatch'],
                dispatch_send_message=xt30_paths['queue'],
            )
            if name in path_targets:
                target = path_targets[name]
                if target not in calls:
                    raise ValueError('X-T30 call path lacks a checked direct edge: ' + name)
                return target
        entry, _ = corpus.verified(name, probe)
        return entry

    lookup = edge('dcfu_lookup_execution_value', keys['callback'], 0xb4)
    emit = edge('dcfu_send_device_notification', keys['callback'], 0xb4)
    dispatch = edge('dispatch_device_notification', emit, 0x24)
    def router_probe(entry):
        queue = edge('dispatch_send_message', entry, 0x100)
        return dict(entry=entry, queue=queue), {}
    if xt30_paths is not None:
        router_entry = xt30_paths['router']
        router, _ = router_probe(router_entry)
    else:
        router, _ = corpus.verified('device_notification_router', router_probe)
    sites.update({lookup: 'lookup', emit: 'emit', dispatch: 'device_callback',
                  router['entry']: 'router', router['queue']: 'queue'})
    def dispatcher_probe(entry):
        if edge('usb_debug_key_or_command', entry, 0x300) != gate['handler']:
            raise ValueError('Dispatcher calls a different key parser')
        return entry, {}
    if xt30_paths is not None:
        dispatcher = xt30_paths['service_dispatcher']
        dispatcher_probe(dispatcher)
    else:
        dispatcher, _ = corpus.verified('usb_service_debug_dispatch', dispatcher_probe)
    sites[dispatcher] = 'debug_dispatch'
    for caller, size in ((gate['handler'], 0x130), (keys['callback'], 0xb4),
                         (router['entry'], 0x100)):
        for ins in corpus.instructions(caller, size):
            if ins.mnemonic != 'bl':
                continue
            target = ins.operands[0].imm
            if target == gate['reader']:
                sites[ins.address + 4] = 'gate_result'
            elif target in (lookup, emit, router['queue']):
                sites[ins.address + 4] = sites[target] + '_result'
    limits = []
    try:
        receiver = queue_receiver(corpus)
    except ValueError as error:
        if xt30_paths is None:
            limits.append(str(error))
        else:
            limits.append('X-T30 FF80 notification-to-event-state dataflow is unverified')
    else:
        sites[receiver['entry']] = 'ui_receive'
        sites[receiver['result']] = 'ui_receive_result'
    if xt30_paths is not None:
        event_path = xt30_paths['ui_event']
        sites[event_path['loop_entry']] = 'ui_event_loop'
        for site in event_path['query_result_sites']:
            sites[site] = 'ui_event_result'
        sites[event_path['wait_call']] = 'ui_queue_wait'
        sites[event_path['wait_result']] = 'ui_queue_wait_result'
        sites[event_path['poll_call']] = 'ui_queue_poll'
        sites[event_path['poll_result']] = 'ui_queue_poll_result'
        action_path = xt30_paths['ui_event_action']
        sites[action_path['recorder_entry']] = 'ui_action_record'
        for variant in xt30_paths['ui_status_trace']['variants']:
            sites[variant['entry']] = 'ui_status_entry'
            for site in variant['returns']:
                sites[site] = 'ui_status_result'
    def menu_gate_probe(entry):
        pending = edge('ui_record_parameter_has_pending_change', entry, 0x60)
        code = corpus.instructions(entry, 0x60)
        if not any(i.op_str == 'r0, #0x56' and i.mnemonic == 'mov' for i in code):
            raise ValueError('Menu eligibility lacks the pending-change selector 0x56')
        return dict(entry=entry, pending=pending), {}
    # This diagnostic path can be absent in older UI generations.
    try:
        eligibility, _ = corpus.verified('ui_machine_70_action_397_helper_2', menu_gate_probe)
    except ValueError:
        eligibility = None
    if eligibility is not None:
        for entry, size, prefix in ((eligibility['entry'], 0x60, 'menu_eligibility'),
                                     (eligibility['pending'], 0x110, 'pending_change')):
            sites[entry] = prefix
            for ins in corpus.instructions(entry, size):
                if ins.mnemonic == 'bl':
                    sites[ins.address] = prefix + '_check'
                    sites[ins.address + 4] = prefix + '_check_result'
                elif ins.mnemonic.startswith('pop') and 'pc' in ins.op_str:
                    sites[ins.address] = prefix + '_result'
    try:
        machine=machine_dispatcher(corpus)
    except ValueError as error:
        machine=None
        limits.append(str(error))
    if machine is not None:
        sites[machine['entry']]='machine_event'
        sites[machine['action']]='machine_action'
        sites[machine['action']+4]='machine_action_result'
    result=dict(sites={str(a): name for a, name in sites.items()},limits=limits,machine=machine)
    if xt30_paths is not None:
        result['static_proof']=xt30_paths
    return result


class KeyTrace:
    """Debugger observations only; never changes registers or guest memory."""
    def __init__(self, board, plan, run):
        self.board, self.run = board, run
        self.sites = {int(a): name for a, name in plan['sites'].items()}
        self.rows = run['key_trace'] = []
        self.event_buffers = {}
        self.have_key_request = False
        self.machine=plan.get('machine')
        static_proof = plan.get('static_proof', {})
        self.ui_event_state = static_proof.get('ui_event', {}).get('state_address')
        self.ui_event_action = static_proof.get('ui_event_action')
        self.notification_route = static_proof.get('notification_route')
        self.ui_status_trace = static_proof.get('ui_status_trace')
        self.ui_status_invocations = {}
        self.latest_event={}

    def observe(self, cpu, core, pc):
        from fujimod.emulator.registers import R0, R1, R3, R5, LR, CPSR, SP
        name = self.sites.get(pc)
        if name is None or len(self.rows) >= 4096:
            return
        if name.startswith(('menu_eligibility', 'pending_change')) and not self.have_key_request:
            return
        if name in ('menu_eligibility_result', 'pending_change_result', 'ui_status_result'):
            condition = int.from_bytes(self.board.read_memory(pc, 4, core), 'little') >> 28
            flags = cpu.reg_read(CPSR)
            n,z,c,v = (bool(flags & (1 << bit)) for bit in (31,30,29,28))
            passes = (z,not z,c,not c,n,not n,v,not v,c and not z,not c or z,
                      n == v,n != v,not z and n == v,z or n != v,True,False)
            if not passes[condition]:
                return
        a, b, lr = (cpu.reg_read(r) for r in (R0, R1, LR))
        def read(address, size):
            return bytes(self.board.read_memory(address, size, core))
        def text(address):
            return read(address, 64).split(b'\0', 1)[0].decode('ascii', errors='replace')
        def status_values():
            banks=self.ui_status_trace['category_bitmaps']
            return dict(category_one=int.from_bytes(read(banks['category_one'],8),'little'),
                        category_two=int.from_bytes(read(banks['category_two'],8),'little'),
                        observed_bytes=[dict(address=address,value=read(address,1)[0])
                                        for address in self.ui_status_trace['observed_byte_addresses']])
        row = dict(stage=name, pc=pc, core=core, lr=lr, r0=a, r1=b,
                   instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if name.startswith('machine_'):
            previous=self.latest_event.get(core)
            machine_id=a if name=='machine_event' else cpu.reg_read(R5)
            row.update(machine_id=machine_id,raw_event=None if previous is None else previous['raw'])
            if name=='machine_event':
                transitions,actions,_,events,counts,states=self.machine['tables']
                def word(address):return int.from_bytes(read(address,4),'little')
                def half(address):return int.from_bytes(read(address,2),'little')
                event,state,count=(half(address+machine_id*2) for address in (events,states,counts))
                table=word(transitions+machine_id*4)
                if table:
                    offset=((event*count+state)&0xffff)*4
                    index=half(table+offset)
                    row.update(state=state,event_index=event,action_index=index,
                               action=word(word(actions+machine_id*4)+index*4))
                row['normalized_event']=None if previous is None else word(previous['address'])
            elif name=='machine_action':
                row['action']=cpu.reg_read(R3)
        elif name == 'ui_receive':
            self.event_buffers[core,cpu.reg_read(SP)] = int.from_bytes(read(a + 4, 4), 'little')
            return
        elif name == 'ui_receive_result':
            restored_bytes=(int.from_bytes(read(pc,4),'little') & 0xffff).bit_count()*4
            address = self.event_buffers.pop((core,cpu.reg_read(SP)+restored_bytes),None)
            if address is None:
                return
            raw = read(address, 16)
            row.update(event=int.from_bytes(raw[:4], 'little'),
                       event_id=int.from_bytes(raw[4:8], 'little'))
            self.latest_event[core]=dict(raw=row['event'],address=address)
        elif name == 'ui_event_result':
            if a != 0 or self.ui_event_state is None:
                return
            raw = read(self.ui_event_state, 12)
            event = int.from_bytes(raw[:4], 'little')
            row.update(event_code=event,
                       event_argument=int.from_bytes(raw[4:8], 'little'),
                       event_flags=int.from_bytes(raw[8:10], 'little'))
            self.latest_event[core] = dict(raw=event, address=self.ui_event_state)
        elif name == 'ui_status_result':
            if self.ui_status_trace is None:
                return
            variant=next((item for item in self.ui_status_trace['variants']
                          if pc in item['returns']),None)
            entry_sp=cpu.reg_read(SP)+variant['return_stack_bytes'] if variant else None
            selector=self.ui_status_invocations.pop((core,entry_sp),None)
            if variant is None or selector not in variant['selectors']:
                return
            row.update(predicate=variant['entry'],selector=selector,predicate_result=a,
                       **status_values())
        elif name == 'ui_status_entry':
            if self.ui_status_trace is None or a not in (0x61,0x62):
                return
            self.ui_status_invocations[core,cpu.reg_read(SP)] = a
            row.update(predicate=pc,selector=a,**status_values())
        elif name == 'ui_action_record':
            if (self.ui_event_action is None or a == 0
                    or lr != self.ui_event_action['record_return']):
                return
            raw = read(self.ui_event_action['event_state'], 12)
            row.update(action_id=a,
                       event_code=int.from_bytes(raw[:4], 'little'),
                       event_argument=int.from_bytes(raw[4:8], 'little'),
                       event_flags=int.from_bytes(raw[8:10], 'little'))
        elif name == 'debug_dispatch':
            if int.from_bytes(read(a + 0x10, 4), 'little') != 5:
                return
        elif name == 'key_request':
            row['request'] = text(b)
            self.have_key_request = True
        elif name == 'key_names':
            row.update(key=text(a), state=text(b))
        elif name == 'lookup':
            row.update(token=text(a), table=b)
        elif name in ('device_callback', 'router'):
            row['event'] = int.from_bytes(read(a, 4), 'little')
            if row['event'] > 0xff:
                return
        elif name == 'queue':
            # Other tasks share this OS API. Keep only the checked router edge.
            if self.sites.get(lr) != 'queue_result':
                return
            message = read(b, 12)
            row.update(channel=a, category=message[3], length=int.from_bytes(message[4:8], 'little'))
            row['event'] = int.from_bytes(read(int.from_bytes(message[8:12], 'little'), 4), 'little')
            if row['event'] > 0xff and self.notification_route is None:
                return
        self.rows.append(row)
