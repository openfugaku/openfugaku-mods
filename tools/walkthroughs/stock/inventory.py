"""Empty mod inventory with observations resolved from the selected catalog."""
from emulator.viewer.camera_catalog import CameraCatalog
from tools.bringup.reference_inputs import firmware_document


class StockInventory:
    def __init__(self, firmware_id):
        self.camera_catalog = catalog = CameraCatalog.load(firmware_id)
        self.build = None
        self.manifest = dict(mode='stock', target=firmware_id,
            firmware_sha256=catalog.entry['source']['sha256'], mods=[], libs=[])
        self.symbols = catalog.stock_symbols()
        self.symbol_sizes = {}
        # Bodies without decoded menu tables run only the stock features that need no menu.
        self.menu = {}
        if 'menus' in catalog.data:
            document = firmware_document(catalog.entry)
            remote = document['facts'].get('remote_menu', {}).get('value')
            if remote is None:
                raise ValueError('Stock walkthroughs require located remote-menu observations')
            self.menu['cursor_active'] = remote['menu_active_address'] - catalog.cursor_address(self.symbols)
        self.qfn = self.binding = self.canvas = self.choice_sets = {}
        self.action_choice_owners = {}
        self.items = self.native_settings = self.native_by_node = {}
        self.inline_choices = self.binding_choices = self.canvas_hosts = {}
        self.action_choice_owners = {}
        self.requirements = self.option_requirements = self.screen_requirements = set()
        # No mod actions, so no picker owns an action choice.
        self.action_choice_owners = {}
