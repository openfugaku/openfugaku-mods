"""Compile inline choice declarations and verify complete canvas enrollment."""
import struct

FIELDS = ('owner', 'host', 'screen', 'row', 'callback', 'count', 'value_address',
          'values', 'stride', 'table_count', 'last_value')


def inspect(inventory):
    section = inventory.elf.get_section_by_name('.x70mod.walkthrough_inline_choices')
    layout = inventory.elf.get_section_by_name('.x70mod.walkthrough_inline_layout')
    if not layout:
        if inventory.canvas_hosts or section and section['sh_size']:
            raise ValueError('Rebuild canvas hosts: inline compiler layout is missing')
        return {}
    if layout['sh_flags'] & 2 or layout['sh_size'] != 20:
        raise ValueError('Inline choices require unloaded compiler metadata')
    magic, version, width, *offsets = struct.unpack('<5I', layout.data())
    if (magic != 0x78575449 or version != 1 or width != len(FIELDS)*4
            or not inventory.canvas
            or any(offset % 4 or offset > inventory.canvas['screen_size']-4 for offset in offsets)):
        raise ValueError('Invalid inline choice compiler layout')
    result = {}
    if section and section['sh_size']:
        if section['sh_flags'] & 2:
            raise ValueError('Inline choices require unloaded compiler metadata')
        if section['sh_size'] % width:
            raise ValueError('Invalid inline choice compiler layout')
        owners = {int(s['address'], 0):s for s in inventory.manifest['symbols'] if 'mod' in s}
        for values in struct.iter_unpack('<'+'I'*len(FIELDS), section.data()):
            row = dict(zip(FIELDS, values))
            symbol = owners.get(row['owner'])
            host = inventory.canvas_hosts.get(row['host'])
            if (not symbol or row['owner'] in result or not host or row['screen'] not in host['screens']
                    or not 1 <= row['count'] <= 48 or not row['value_address'] or not row['callback']):
                raise ValueError('Invalid inline choice owner/host/capacity')
            count = row['table_count']
            if row['values']:
                if (not count or count not in (row['count'], row['count']-1) or row['stride'] < 4 or row['stride'] % 4):
                    raise ValueError('Invalid inline choice value table')
                end = row['values']+(count-1)*row['stride']+4
                if not any(section['sh_flags'] & 2 and not section['sh_flags'] & 1
                           and section['sh_type'] != 'SHT_NOBITS'
                           and section['sh_addr'] <= row['values'] < end <= section['sh_addr']+section['sh_size']
                           for section in inventory.elf.iter_sections()):
                    raise ValueError('Inline choice value table must be immutable linked bytes')
                values = [inventory.word(row['values']+i*row['stride']) for i in range(count)]
                if count < row['count']:
                    values.append(row['last_value'])
            else:
                if count or row['stride']:
                    raise ValueError('Invalid linear inline choice values')
                values = list(range(row['count']))
            if len(set(values)) != len(values):
                raise ValueError('Inline choice values overlap')
            row.update(identity=symbol['mod']+'/'+symbol['name'], name=symbol['name'],
                       mod=symbol['mod'], accepted_values=tuple(values))
            result[row['owner']] = row
    # Every inline row in an enrolled host requires metadata. Adding a row or
    # callback cannot silently leave coverage unchanged.
    expected = set()
    for host in inventory.canvas_hosts:
        table = inventory.word(host+inventory.canvas['screens'])
        count = inventory.word(host+inventory.canvas['screen_count'])
        for index in range(count):
            screen = table+index*inventory.canvas['screen_size']
            callback = inventory.word(screen+offsets[1])
            if callback:
                id = inventory.word(screen+inventory.canvas['id'])
                expected.update((host,id,row,callback)
                                for row in range(inventory.word(screen+offsets[0])))
    actual = [(r['host'],r['screen'],r['row'],r['callback']) for r in result.values()]
    if len(set(actual)) != len(actual) or set(actual) != expected:
        raise ValueError('Canvas inline rows differ from compiled choice enrollment')
    return result


