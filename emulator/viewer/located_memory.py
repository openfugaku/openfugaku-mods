"""RAM-only menu observations from a whole-instruction-checked body layout."""
from .menu_animation import animation_state
from .task_table import TaskTable
from .vglib_memory import VglibLayout, VglibMemory
from tools.bringup.state_value import read_field


def read_screen(catalog, read):
    observation = catalog.data['observation']
    menu = observation.get('menu')
    screen = menu['screen'] if menu is not None else observation['photos']['playback']['screen']
    if type(screen.get('address')) is not int or screen['address'] <= 0:
        raise ValueError('Native screen requires a checked address')
    if type(screen.get('width')) is not int or screen['width'] != 2:
        raise ValueError('Native screen must be a checked halfword')
    return int.from_bytes(read(screen['address'], screen['width']), 'little')


# The standing REC request of a movie recording, and the REC input mode it records in.
MOVIE_REQUEST=1<<9
MOVIE_INPUT_MODE=0x2c

class LocatedMenuMemory:
    def __init__(self,board,catalog,symbols):
        from tools.bringup.locators.menu_completion import locate
        self.board,self.catalog,self.symbols=board,catalog,symbols
        self.layout=locate(catalog.firmware_id)
        self._task_layout_signature=None
        self._task_tables=None
        display=self.layout['display']
        self.memory=VglibMemory(self.read,self.inspect,VglibLayout(self.layout['render']['base'],
            display['saved_bank'],display['lcd_selector'],display['bridge_mode'],
            display['queue'],display['event'],display['counter']))

    def read(self,address,size):
        return bytes(self.board.read_memory(address,size,0))

    def inspect(self,address,size):
        return bytes(self.board.inspect_memory(address,size,0))

    def word(self,address):
        return int.from_bytes(self.read(address,4),'little')

    def _descriptor(self,pointer):
        descriptor=self.memory.physical(pointer)
        return descriptor if 0<descriptor<0x20000000-40 else None

    def _tasks(self):
        """The stock menu tasks, decoded again only when a task identity changed."""
        tasks={};layout=self.layout['tasks']
        # The catalog layout is static in normal operation, but remains mutable
        # for callers and tests. Rebuild the decoders if it changes.
        signature=(layout['descriptor_offset'],layout['entry_offset'],tuple(layout['entries'].items()),tuple(
            (table['core'],table['base'],table['count'],table['stride'])
            for table in layout['tables']))
        if signature!=self._task_layout_signature:
            roles={}
            for role,entry in layout['entries'].items():
                roles.setdefault(entry,[]).append(role)
            self._task_tables=[TaskTable(roles,self._descriptor,stride=table['stride'],
                    descriptor_offset=layout['descriptor_offset'],entry_offset=layout['entry_offset'])
                for table in layout['tables']]
            self._task_layout_signature=signature
        found=[(table['core'],*task) for table,decoder in zip(layout['tables'],self._task_tables,strict=True)
            for task in decoder.selected(table['base'],
                self.inspect(table['base'],table['count']*table['stride']),self.inspect)]
        # Subscribe the wait to every row's identity and to no other task field:
        # the inspected table also holds bytes whose stores would be extra wakes.
        self.board.read_memory_many(
            [span for decoder in self._task_tables for span in decoder.identities],cpu_id=0)
        for core,role,address,_ in found:
            if role in tasks:raise ValueError('Ambiguous stock menu task: '+role)
            tasks[role]=dict(cpu=core,tcb=address,
                status=self.read(address+layout['status_offset'],1)[0],
                wait_record=self.word(address+0x14))
        if set(tasks)!=set(layout['entries']):
            raise ValueError('Stock menu tasks are not initialized')
        return tasks

    def probe(self):
        from tools.bringup.ui_readiness import state
        tasks=self._tasks()
        plan=self.catalog.data['boot']['probe_plan']
        cursor=self.catalog.cursor_address(self.symbols);fields=self.catalog.cursor_layout.fields
        pointer=self.word(cursor+fields['pointer'])
        current_page = read_screen(self.catalog, self.read)
        ui_mode=read_field(self.read,plan,'ui_mode')
        ui_pending=read_field(self.read,plan,'pending_ui_mode')
        readiness=state(self.read,plan['ui_readiness'])
        settled=tasks['main_ui']['status']==0x12 and tasks['uilib']['status']==0x12 and not ui_pending
        # A menu slide (the X30 film picker's) keeps drawing after both UI
        # tasks are idle; its intermediate frames are not the settled screen.
        animation=animation_state(self.board,self.symbols['ov48b_callback_state'],self.symbols['ov48b_object_lists'])
        # Only a stock operation alert (its timer) remains; the key itself was consumed.
        alert_only=bool(readiness.get('operation_alert_timer')) and settled and not readiness['requests_pending']
        # A movie recording keeps its own REC request (category two, bit 9)
        # standing until the movie is saved; it is no pending UI work.
        recording_only=(readiness['category_two']==MOVIE_REQUEST and not readiness['category_one']
                        and not readiness['input_pending'] and ui_mode==self.catalog.modes['record']
                        and self.word(self.symbols['ui_input_settings'])==MOVIE_INPUT_MODE)
        pending=readiness['pending'] and not recording_only
        return dict(ui_idle=settled and not pending and not animation['pending'],alert_only=alert_only,
            tasks=tasks,menu_pointer=pointer,cursor=self.word(cursor+fields['cursor'])if pointer else None,
            subcursor=self.word(cursor+fields['subcursor'])if 'subcursor'in fields else None,
            current_page=current_page,ui_mode=ui_mode,
            copied_command=int.from_bytes(self.read(self.layout['render']['base'],2),'little'))
