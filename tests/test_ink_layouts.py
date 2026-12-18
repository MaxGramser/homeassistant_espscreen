"""Every card on a glass of ink: a word or a glyph is ink or paper, never a tone between (docs/PAPER.md, "The theme's ink
table": in two inks that tone is a raster through a letter, and in four greys a word that reads as not there).

The cards are the layout audit's (test_layout_audit: every type of the catalogue with each face and control set, at every
size, with a short and a long name), drawn by the real firmware in WebAssembly as a board of e-paper: in two inks and in
four, light and dark. Beside the host render's ink audit, which looks at the pixels of the pictures a round takes."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import test_layout_audit as audit  # noqa: E402

# What is there but not lit has the lighter grey where the panel has one (theme::unlit): the other letters of the word
# clock. In two inks they are the card's own paper.
UNLIT = {'screen-words': {0xAAAAAA, 0x555555}}


@unittest.skipIf(audit.missing_reason(), audit.missing_reason() or '')
class InkLayouts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        stale = audit.stale_reason()
        if stale:
            raise unittest.SkipTest(stale)
        paper = next(screen for screen in audit.boards() if screen['board'] == 'reterminalsticky' and not screen.get('finest')
                     and screen['width'] > screen['height'])
        cls.layouts = audit.layouts(paper)
        cls.reports = audit.audit([{**paper, 'key': f'{inks} inks, {"dark" if dark else "light"}', 'inks': inks, 'dark': dark, 'layouts': cls.layouts}
                                   for inks in (2, 4) for dark in (False, True)])

    def test_every_card_was_laid_out(self):
        self.assertEqual([f"{r['screen']}: {r['layout']}: {r['error']}" for r in self.reports if 'error' in r], [])
        self.assertEqual(len(self.reports), 4 * len(self.layouts))

    def test_words_and_glyphs_are_ink_or_paper(self):
        faults = set()
        for report in self.reports:
            kind = report['layout'].split(' ')[0]
            allowed = {0x000000, 0xFFFFFF} | (UNLIT.get(kind, set()) if report['screen'].startswith('4') else set())
            for part in report['objects']:
                if part.get('type') == 'label' and part.get('text', '').strip() and (part['color'] not in allowed or part.get('opa', 255) < 255):
                    faults.add(f"{report['screen']}: {kind}: {part['text'][:12]!r} in {part['color']:06x} at {part.get('opa')}")
        self.assertEqual(sorted(faults), [])


if __name__ == '__main__':
    unittest.main()
