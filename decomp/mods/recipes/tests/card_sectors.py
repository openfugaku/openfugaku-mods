"""Locate a file's first data sector on a FAT32 test medium."""
import json


def first_file_sector(medium, path):
    geometry = json.loads(medium.geometry())
    fat_start = geometry['fat_start']
    data_start = geometry['data_start']
    sectors_per_cluster = geometry['sectors_per_cluster']

    def chain(first):
        cluster = first
        while 2 <= cluster < 0x0ffffff8:
            yield cluster
            fat_byte = cluster * 4
            fat_sector = medium.sector(fat_start + fat_byte // 512)
            cluster = int.from_bytes(fat_sector[fat_byte % 512:fat_byte % 512 + 4], 'little') & 0x0fffffff

    def short_name(component):
        stem, dot, extension = component.upper().partition('.')
        if len(stem) > 8 or len(extension) > 3:
            raise ValueError(f'Not an 8.3 card path component: {component}')
        return stem.encode().ljust(8, b' ') + extension.encode().ljust(3, b' ')

    directory = geometry['root_cluster']
    components = path.strip('/').split('/')
    for index, component in enumerate(components):
        target = short_name(component)
        found = None
        for directory_cluster in chain(directory):
            first = data_start + (directory_cluster - 2) * sectors_per_cluster
            for lba in range(first, first + sectors_per_cluster):
                sector = medium.sector(lba)
                for offset in range(0, 512, 32):
                    entry = sector[offset:offset + 32]
                    if entry[0] == 0:
                        break
                    if entry[0] == 0xe5 or entry[11] == 0x0f or entry[:11] != target:
                        continue
                    cluster = int.from_bytes(entry[26:28], 'little')
                    cluster |= int.from_bytes(entry[20:22], 'little') << 16
                    found = (cluster, entry[11])
                    break
                if found is not None or sector[:1] == b'\0':
                    break
            if found is not None:
                break
        if found is None:
            raise ValueError(f'Card path is missing: {component}')
        directory, attributes = found
        if index + 1 == len(components):
            if attributes & 0x10:
                raise ValueError(f'Card path is a directory: {path}')
            return data_start + (directory - 2) * sectors_per_cluster
        if not attributes & 0x10:
            raise ValueError(f'Card path parent is not a directory: {component}')
    raise ValueError(f'Card path is empty: {path}')
