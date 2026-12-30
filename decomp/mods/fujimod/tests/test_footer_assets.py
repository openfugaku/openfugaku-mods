"""Footer assets cover the registered EXR II and XP4 SD card body names and remain reproducible."""
import json
from pathlib import Path
import unittest

HERE=Path(__file__).resolve().parents[1]
from decomp.mods.fujimod import render_assets
from tools import firmware_registry


class FooterAssetsTests(unittest.TestCase):
    def test_every_registered_exr2_body_name_fits_the_declared_glyph_table(self):
        glyphs={g['ch'] for g in render_assets.font_sheet()[1]}
        for entry in firmware_registry.entries().values():
            if entry['generation'].get('processor')=='EXR Processor II':
                self.assertLessEqual(set(entry['model']),glyphs,entry['id'])
        # What a release ships; username-only letters stay out (test_community_builder.py).
        self.assertLessEqual(len(glyphs-set(render_assets.USERNAME_ONLY)),64)

    def test_every_xp4_sd_card_body_name_fits_the_declared_glyph_table(self):
        # The X-Pro3 2.00's card target is xpro3-200-xp4 (tools/sd_boot/xp4_mods.card_target_name).
        from tools.sd_boot import xp4_mods
        glyphs={g['ch'] for g in render_assets.font_sheet()[1]}
        def card_body(fid):
            path=HERE.parent/'targets'/(xp4_mods.card_target_name(fid)+'.json')
            return path.is_file() and json.loads(path.read_text()).get('backend')=='xp4'
        bodies={entry['id']:entry['model'] for entry in firmware_registry.entries().values()
                if entry['generation'].get('processor')=='X-Processor 4' and card_body(entry['id'])}
        self.assertIn('xpro3-200',bodies)
        self.assertLessEqual(set('unknown'),glyphs)  # source snapshots without Git metadata
        for fid,model in bodies.items():
            self.assertLessEqual(set(model),glyphs,fid)

    def test_committed_font_and_metrics_match_the_renderer(self):
        for name,data in render_assets.render().items():
            self.assertTrue(render_assets.matches_asset(HERE/'assets'/name, data), name)


if __name__=='__main__':unittest.main()
