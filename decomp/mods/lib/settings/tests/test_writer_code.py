"""Checks of the settings generator's emitted C and parser tables that need no build."""
import unittest


class WriterCodeTests(unittest.TestCase):
    def test_zero_default_nested_ref_guards_null_base(self):
        from decomp.mods.lib.settings.generate import writer_code
        schema = {
            '$id': 'settings_zero_parent',
            'type': 'object',
            'properties': {
                'child': {
                    'type': 'object',
                    'properties': {'flag': {'type': 'boolean', 'default': False}},
                },
            },
        }
        code = writer_code(schema, nested_refs=[(('child',), 'stock_choices.schema.json')])
        child = 'settings_stock_choices_t *)&((*value).child)'
        inherited = '(base ? (const settings_stock_choices_t *)&((*base).child) : 0)'
        self.assertIn(f'json_differs_settings_stock_choices((const {child},{inherited})', code)
        self.assertIn(f'json_emit_settings_stock_choices((const {child},{inherited},w)', code)

    def test_a_shared_document_keeps_no_copy_of_its_defaults(self):
        from decomp.mods.lib.settings.generate import writer_code
        schema = {
            '$id': 'settings_shared',
            'type': 'object',
            'properties': {
                'level': {'type': 'integer', 'default': 3},
                'child': {
                    'type': 'object',
                    'properties': {'flag': {'type': 'boolean', 'default': False}},
                },
            },
        }
        code = writer_code(schema, nested_refs=[(('child',), 'stock_choices.schema.json')],
                           is_shared_root=True)
        self.assertIn('bool json_differs_settings_shared(', code)
        self.assertIn('(*value).level != (base ? (*base).level : 3)', code)
        self.assertIn('json_defaults_settings_stock_choices((settings_stock_choices_t *)&((*value).child));', code)
        self.assertNotRegex(code, r'static [^\n(]*\bdefaults\b')

    def test_one_c_type_with_two_item_defaults_is_refused(self):
        from decomp.mods.lib.settings.generate import GenerationError, writer_code
        def curve(default):
            return {'type': 'object', 'js2cType': 'curve_t', 'properties': {'points': sized_items(default)}}
        writer_code(document(red=curve(1), blue=curve(1)))
        with self.assertRaisesRegex(GenerationError, 'Two shapes share C type curve_t'):
            writer_code(document(red=curve(1), blue=curve(5)))


def document(**properties):
    return {'$id': 'settings_sample', 'type': 'object', 'properties': properties}


def integer(minimum=0, maximum=9, default=0):
    return {'type': 'integer', 'js2cType': 'int32_t', 'minimum': minimum, 'maximum': maximum, 'default': default}


def sized_items(default):
    return {'type': 'array', 'maxItems': 3,
            'items': {'type': 'object', 'properties': {'width': integer(default=default)}}}


class ParserTableTests(unittest.TestCase):
    def tables(self, schema, **options):
        from decomp.mods.lib.settings.generate import parser_tables
        return parser_tables(schema, **options)

    def refuses(self, message, **properties):
        from decomp.mods.lib.settings.generate import GenerationError
        with self.assertRaisesRegex(GenerationError, message):
            self.tables(document(**properties))

    def test_objects_that_differ_only_in_defaults_share_a_table(self):
        def color(default):
            return {'type': 'object', 'properties': {'hue': integer(default=default)}}
        code = self.tables(document(red=color(0), blue=color(5)))
        self.assertEqual(code.count('X70_JSON_FIELD(settings_sample_red_t, hue,'), 1)
        self.assertIn('X70_JSON_FIELD(settings_sample_t, blue, "blue", OBJECT, 1, red_fields, ', code)

    def test_objects_with_another_range_member_order_or_type_have_their_own_table(self):
        a, b = integer(), integer(maximum=8)
        for second in ({'x': a, 'y': b}, {'y': a, 'x': a}, {'x': a, 'y': {**a, 'js2cType': 'uint16_t'}}):
            with self.subTest(second=second):
                code = self.tables(document(one={'type': 'object', 'properties': {'x': a, 'y': a}},
                                            two={'type': 'object', 'properties': second}))
                self.assertIn('"two", OBJECT, 2, two_fields, ', code)

    def test_objects_whose_array_items_have_other_defaults_have_their_own_table(self):
        def curve(default):
            return {'type': 'object', 'properties': {'points': sized_items(default)}}
        code = self.tables(document(red=curve(1), blue=curve(5), green=curve(5)))
        self.assertIn('blue_points_item_defaults = {.width=5};', code)
        self.assertIn('"blue", OBJECT, 1, blue_fields, ', code)
        self.assertIn('"green", OBJECT, 1, blue_fields, ', code)

    def test_a_member_named_like_a_schema_keyword_counts(self):
        def named(name):
            return {'type': 'object', 'properties': {name: integer()}}
        code = self.tables(document(one=named('title'), two=named('default'), three=named('description')))
        self.assertIn('"two", OBJECT, 1, two_fields, ', code)
        self.assertIn('"three", OBJECT, 1, three_fields, ', code)

    def test_array_items_carry_only_defaults_that_are_not_zero(self):
        code = self.tables(document(plain=sized_items(0), sized=sized_items(3)))
        self.assertIn('settings_sample_sized_item_t sized_item_defaults = {.width=3};', code)
        self.assertNotIn('plain_item_defaults', code)

    def test_schemas_the_tables_cannot_express_are_refused(self):
        self.refuses('neither required nor has a default', level={'type': 'integer', 'minimum': 0, 'maximum': 1})
        self.refuses('integer range', level=integer(minimum=-2**31 - 1))
        self.refuses('integer range', level=integer(maximum=2**32))
        self.refuses('empty name', mode={'type': 'string', 'enum': ['', 'on'], 'default': 'on'})
        self.refuses('too long', name={'type': 'string', 'maxLength': 1024, 'default': ''})
        def grid(item):
            return {'type': 'array', 'maxItems': 2, 'items': {'type': 'array', 'maxItems': 2, 'items': item}}
        self.refuses('array of arrays', grid=grid({'type': 'object', 'properties': {'width': integer()}}))
        self.refuses('array of arrays', grid=grid({'type': 'array', 'maxItems': 2, 'items': integer()}))
        self.tables(document(grid=grid(integer())))
        self.refuses('field table bound', **{f'f{i}': integer() for i in range(65)})


if __name__ == '__main__':
    unittest.main()
