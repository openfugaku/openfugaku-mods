"""FILM ICONS packs: generated tables, camera builder and pack selection.

The camera builder (icon-packs/icon_packs.c) runs on the host against the
X70's own MONOCHROME template blobs and must produce exactly the GVFF bytes
of icon_packs.build_blob(); selection runs against stub stock getters.
"""
from pathlib import Path
import shutil
import struct
import subprocess
import unittest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
from decomp.mods.lib.films import film_icon_packs as icon_packs  # noqa: E402

OUT = HERE / 'out' / 'tests' / 'icon-packs'
SLUGS = icon_packs.SLUGS
MONOCHROME = SLUGS.index('monochrome')

HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "film_icon_packs.h"

static unsigned char templates_raw[2][4096];
static unsigned char classic_chrome[2][64];
static int refuse_memory;
static unsigned int allocations;

void *x70_malloc(unsigned int bytes)
{
    if (refuse_memory) return 0;
    ++allocations;
    return malloc(bytes);
}

void x70_free(void *block) { free(block); }

/* lib/vectors: atlases that rasterized the film icon ids drop them. */
static unsigned int artwork_changes;
void FM_Vectors_artworkChanged(void) { ++artwork_changes; }

const unsigned int film_icon_pack_ids[FILM_ICON_PACK_SLUGS][2] = {IDS};
const struct film_stock_icon film_stock_icons[] = {{0, 0}};

/* Stock getter behind the lib/resources hook: alias first, then stock. */
unsigned short *ov48b_bitmap_data(unsigned int id)
{
    const unsigned short *alias = x70_bitmap_data_alias(id);
    if (alias) return (unsigned short *)alias;
    if (id == FILM_ICON_PACK_TEMPLATE_PICKER) return (unsigned short *)templates_raw[0];
    if (id == FILM_ICON_PACK_TEMPLATE_Q) return (unsigned short *)templates_raw[1];
    if (id == film_icon_pack_ids[FILM_ICON_PACK_SLUG_CLASSIC_CHROME][0]) return (unsigned short *)classic_chrome[0];
    if (id == film_icon_pack_ids[FILM_ICON_PACK_SLUG_CLASSIC_CHROME][1]) return (unsigned short *)classic_chrome[1];
    return 0;
}

static void load(const char *path, unsigned char *out, size_t capacity)
{
    FILE *file = fopen(path, "rb");
    assert(file);
    assert(fread(out, 1, capacity, file) > 0);
    fclose(file);
}

static const unsigned char *blob(unsigned int slug, unsigned int style)
{
    return (const unsigned char *)x70_bitmap_data_alias(film_icon_pack_ids[slug][style]);
}

static unsigned int gvff_size(const unsigned char *data)
{
    unsigned int paths = *(const unsigned int *)(data + 0x14), end = FILM_ICON_PACK_PREFIX;
    while (paths-- > 1) {
        unsigned int segments = *(const unsigned int *)(data + end + 44);
        unsigned int points = *(const unsigned int *)(data + end + 48);
        end += 52 + segments + 4 - segments % 4 + points;
    }
    return end;
}

int main(int argc, char **argv)
{
    const unsigned char *first[FILM_ICON_PACK_SLUGS][2];
    const unsigned char *mono_picker, *mono_q;
    const unsigned char *mono_current;
    const unsigned short *editor;
    unsigned char editor_scratch[4096];
    const void *editor_prepared = 0;
    unsigned int slug, style, pack, editor_id;
    char letter[2] = {0, 0};
    FILE *dump, *monograms;
    assert(argc == 5);
    load(argv[1], templates_raw[0], sizeof templates_raw[0]);
    load(argv[2], templates_raw[1], sizeof templates_raw[1]);
    assert(!film_icon_pack_check_template(templates_raw[0], 0));
    assert(!film_icon_pack_check_template(templates_raw[1], 1));
    assert(film_icon_pack_check_template(templates_raw[0], 1) == FILM_ICON_PACK_TEMPLATE);

    /* STOCK: nothing is aliased (LEICA X has its own stock-style artwork). */
    assert(film_icon_pack_current() == FILM_ICON_PACK_STOCK);
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        for (style = 0; style < 2; ++style)
            assert(blob(slug, style) == 0);

    /* Refusals leave the drawn pack alone. */
    assert(film_icon_pack_select(FILM_ICON_PACKS + 1) == FILM_ICON_PACK_INVALID);
    assert(film_icon_pack_status == FILM_ICON_PACK_INVALID && film_icon_pack_current() == 0);
    templates_raw[1][0] = 'X';
    assert(film_icon_pack_select(1) == FILM_ICON_PACK_TEMPLATE && film_icon_pack_current() == 0);
    templates_raw[1][0] = 'G';
    refuse_memory = 1;
    assert(film_icon_pack_select(1) == FILM_ICON_PACK_NO_MEMORY && film_icon_pack_current() == 0);
    assert(allocations == 0 && film_icon_pack_heap_bytes == 0);
    assert(artwork_changes == 0);
    refuse_memory = 0;

    /* The editor pins own art to TILES while the user-selected pack stays STOCK. */
    editor_id = film_icon_editor_art(film_icon_pack_ids[0][0]);
    editor = x70_bitmap_data_alias(editor_id);
    assert(editor_id != film_icon_pack_ids[0][0] && editor && film_icon_pack_current() == 0);
    assert(film_icon_editor_prepare_vector(editor_id, editor, editor_scratch,
        sizeof editor_scratch, &editor_prepared) == 1);
    assert(editor_prepared == editor_scratch);
    assert(*(const unsigned int *)((const unsigned char *)editor + 164) == 2);
    assert(*(const unsigned int *)(editor_scratch + 164) == 0);
    assert(film_icon_editor_prepare_vector(0xff000f80u, editor, editor_scratch,
        sizeof editor_scratch, &editor_prepared) == 0);
    assert(x70_bitmap_data_alias(film_icon_pack_ids[0][0]) == 0);
    assert(film_icon_editor_art(0xff000f80u) == 0xff000f80u);

    /* TILES: built once, every film icon id answered by an aligned blob. */
    assert(film_icon_pack_select(1) == 0 && film_icon_pack_current() == 1 && film_icon_pack_status == 0);
    /* The ids now answer other data: rasterized copies must go, once. */
    assert(artwork_changes == 1);
    assert(film_icon_pack_select(1) == 0 && artwork_changes == 1);
    assert(allocations == 1 && film_icon_pack_heap_bytes == film_icon_packs[0].bytes + FILM_ICON_PACK_ALIGN);
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        for (style = 0; style < 2; ++style) {
            first[slug][style] = blob(slug, style);
            assert(first[slug][style] && ((size_t)first[slug][style] & (FILM_ICON_PACK_ALIGN - 1)) == 0);
            assert(!memcmp(first[slug][style], "GVFF", 4));
        }
    assert(x70_bitmap_data_alias(0xff000999u) == 0 && x70_bitmap_data_alias(0x123u) == 0);

    /* FRAMES: its own memory; TILES again reuses its blobs, no rebuild. */
    assert(film_icon_pack_select(2) == 0 && film_icon_pack_current() == 2 && allocations == 2);
    assert(artwork_changes == 2);
    assert(x70_bitmap_data_alias(editor_id) == editor);
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        for (style = 0; style < 2; ++style) {
            const unsigned char *frame = blob(slug, style);
            assert(frame && frame != first[slug][style]);
            assert(frame + 4 <= first[0][0] || frame >= first[0][0] + film_icon_packs[0].bytes);
        }
    assert(film_icon_pack_select(1) == 0 && allocations == 2 && artwork_changes == 3);
    for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
        for (style = 0; style < 2; ++style) assert(blob(slug, style) == first[slug][style]);

    /* Every pack's blobs, for the byte comparison with film_icon_packs.py. */
    dump = fopen(argv[3], "wb");
    assert(dump);
    for (pack = 1; pack <= FILM_ICON_PACKS; ++pack) {
        assert(film_icon_pack_select(pack) == 0);
        for (slug = 0; slug < FILM_ICON_PACK_SLUGS; ++slug)
            for (style = 0; style < 2; ++style) {
                unsigned int size = film_icon_pack_blob_size(&film_icon_packs[pack - 1], slug);
                fwrite(&size, 4, 1, dump);
                fwrite(blob(slug, style), 1, size, dump);
            }
    }
    fclose(dump);

    /* Back to STOCK at once. */
    assert(film_icon_pack_select(0) == 0 && blob(0, 0) == 0);
    assert(film_icon_monogram_id(0, 0) == 0);
    for (letter[0] = 'A'; letter[0] <= 'Z'; ++letter[0]) {
        assert(film_icon_monogram_update(0, letter) == 0);
        assert(x70_bitmap_data_alias(film_icon_monogram_id(0, 0)) != 0);
        assert(x70_bitmap_data_alias(film_icon_monogram_id(0, 1)) != 0);
    }
    assert(film_icon_monogram_update(0, "a") == 0);
    assert(film_icon_monogram_update(0, "q") == 0);
    assert(film_icon_monogram_update(0, "AqZz") == 0);
    const unsigned int first_monogram = film_icon_monogram_id(0, 0);
    mono_picker = (const unsigned char *)x70_bitmap_data_alias(first_monogram);
    mono_q = (const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(0, 1));
    assert(mono_picker && mono_q && !memcmp(mono_picker, "GVFF", 4) && !memcmp(mono_q, "GVFF", 4));
    monograms = fopen(argv[4], "wb");
    assert(monograms);
    { unsigned int size = gvff_size(mono_picker); fwrite(&size, 4, 1, monograms); fwrite(mono_picker, 1, size, monograms); }
    { unsigned int size = gvff_size(mono_q); fwrite(&size, 4, 1, monograms); fwrite(mono_q, 1, size, monograms); }
    fclose(monograms);
    assert(film_icon_monogram_update(0, "AqZz") == 0);
    assert((const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(0, 0)) == mono_picker);
    refuse_memory = 1;
    assert(film_icon_monogram_update(0, "New") == FILM_ICON_PACK_NO_MEMORY);
    assert((const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(0, 0)) == mono_picker);
    refuse_memory = 0;
    assert(film_icon_monogram_update(0, "AA") == 0);
    assert(film_icon_monogram_id(0, 0) != first_monogram);
    assert((const unsigned char *)x70_bitmap_data_alias(first_monogram) == mono_picker);
    assert(film_icon_monogram_update(0, "AB") == 0);
    assert(film_icon_monogram_update(0, "AC") == 0);
    mono_current = (const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(0, 0));
    assert(film_icon_monogram_update(0, "AD") == FILM_ICON_MONOGRAM_LIMIT);
    assert(film_icon_monogram_status == FILM_ICON_MONOGRAM_LIMIT);
    assert((const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(0, 0)) == mono_current);
    /* Letters seen before reuse their blobs, at the limit too: in another
       slot, and in a slot cleared and filled again. */
    assert(film_icon_monogram_update(1, "AqZz") == 0);
    assert((const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(1, 0)) == mono_picker);
    assert(film_icon_monogram_update(0, "") == 0 && film_icon_monogram_id(0, 0) == 0);
    assert(film_icon_monogram_update(0, "AC") == 0);
    assert((const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(0, 0)) == mono_current);
    assert(film_icon_pack_select(1) == 0);
    assert((const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(0, 0)) == mono_current);
    assert(film_icon_pack_select(2) == 0);
    assert((const unsigned char *)x70_bitmap_data_alias(film_icon_monogram_id(0, 0)) == mono_current);
    assert(film_icon_pack_select(0) == 0);
    assert(film_icon_monogram_update(0, "") == 0 && film_icon_monogram_id(0, 0) == 0);
    return 0;
}
'''


def templates():
    from tools.film_sim_recipes import DEFAULT_ELF, Firmware
    return icon_packs.check_templates(Firmware(DEFAULT_ELF))


class IconPacks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = icon_packs.packs()

    def test_generated_files_are_current(self):
        self.assertEqual(icon_packs.OUTPUT.read_text(), icon_packs.render_c(self.data))
        self.assertEqual(icon_packs.HEADER.read_text(), icon_packs.render_header())

    def test_geometry_fits_the_compact_tables(self):
        for name, _, _, icons in self.data:
            self.assertEqual([slug for slug, _, _ in icons], list(SLUGS))
            for slug, paths, (scale, dx, dy) in icons:
                points = [p for rings in paths for ring in rings for point in ring for p in point]
                # Picker artwork stays in its 36-unit cell; the Q refit in 80x48.
                self.assertTrue(all(0 <= p <= 36 * icon_packs.POINT for p in points), (name, slug))
                for axis, offset, limit in ((0, dx, 80), (1, dy, 48)):
                    values = [(ring_point[axis] * scale + offset) / icon_packs.FIXED
                              for rings in paths for ring in rings for ring_point in ring]
                    self.assertGreaterEqual(min(values), -0.01, (name, slug))
                    self.assertLessEqual(max(values), limit + 0.01, (name, slug))
                    self.assertLess(max(abs(v) * icon_packs.FIXED for v in values), 2 ** 31)

    def test_host_builder_matches_reference_and_selection(self):
        cc = shutil.which('cc')
        if not cc:
            self.skipTest('no host C compiler')
        blobs = templates()
        OUT.mkdir(parents=True, exist_ok=True)
        for style, blob in blobs.items():
            (OUT / f'template-{style}.bin').write_bytes(blob)
        ids = [(0xff000426, 0xff00057e) if index == MONOCHROME else (0xff000a00 + 2 * index, 0xff000a01 + 2 * index)
               for index in range(len(SLUGS))]
        source = OUT / 'harness.c'
        source.write_text(HARNESS.replace('{IDS}', '{' + ','.join(f'{{{a:#x}u,{b:#x}u}}' for a, b in ids) + '}'))
        executable = OUT / 'harness'
        subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                        '-DFILM_ICON_PACKS_HOST', '-I', str(HERE / 'icon-packs' / 'include'),
                        '-I', str(HERE.parent / 'resources' / 'include'),
                        '-I', str(HERE.parent / 'vectors' / 'include'),
                        '-I', str(ROOT / 'decomp' / 'mods' / 'include'),
                        '-I', str(HERE / '..' / 'word-access' / 'include'),
                        str(HERE / '..' / 'word-access' / 'word_access.c'),
                        str(HERE / 'icon-packs' / 'icon_packs.c'), str(icon_packs.OUTPUT), str(source),
                        '-o', str(executable)], check=True)
        dump = OUT / 'blobs.bin'
        monogram_dump = OUT / 'monograms.bin'
        subprocess.run([str(executable), str(OUT / 'template-picker.bin'), str(OUT / 'template-q.bin'), str(dump), str(monogram_dump)],
                       check=True)
        from tools.gvff import GVFF
        raw, at = dump.read_bytes(), 0
        for name, _, _, icons in self.data:
            total = 0
            for slug, paths, transform in icons:
                for style in ('picker', 'q'):
                    size, = struct.unpack_from('<I', raw, at)
                    camera = raw[at + 4:at + 4 + size]
                    at += 4 + size
                    reference = icon_packs.build_blob(blobs[style], style, paths, transform)
                    self.assertEqual(camera, reference, (name, slug, style))
                    self.assertEqual(GVFF.parse(reference).serialize(), reference)
                    self.assertEqual(GVFF.parse(reference).size, (36.0, 36.0) if style == 'picker' else (80.0, 48.0))
                    total += icon_packs.aligned(size)
            self.assertIn(f'{name}_points, {total}u', icon_packs.OUTPUT.read_text())
        self.assertEqual(at, len(raw))
        monograms, at = monogram_dump.read_bytes(), 0
        for expected_size in ((36.0, 36.0), (80.0, 48.0)):
            size, = struct.unpack_from('<I', monograms, at)
            value = monograms[at + 4:at + 4 + size]
            vector = GVFF.parse(value)
            self.assertEqual(vector.serialize(), value)
            self.assertEqual(vector.size, expected_size)
            at += 4 + size
        self.assertEqual(at, len(monograms))

    def test_region_and_heap_budget(self):
        # Region: the compact tables only (points dominate). Heap: one
        # pack's blobs, built only when that pack is chosen.
        for name, _, _, icons in self.data:
            points = sum(len(ring) for _, paths, _ in icons for rings in paths for ring in rings)
            heap = sum(2 * icon_packs.aligned(icon_packs.blob_size(paths)) for _, paths, _ in icons)
            self.assertLess(points * 4, 9 * 1024, name)
            self.assertLess(heap, 56 * 1024, name)


if __name__ == '__main__':
    unittest.main()
