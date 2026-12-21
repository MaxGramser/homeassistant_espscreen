# Themes: what is left before they go to dev

Themes (docs/THEMES.md) live on the branch `themes`, here and in tessera-plugins, since 2026-12-21. They stay off dev
until the maintainer says so.

## What is proven

- The standard theme changes nothing: the same fonts and a valid configuration on all 34 boards, and the same pictures
  of the 4-inch Guition, the CYD, the 10-inch and e-paper.
- Synth and Paper drawn on every kind of card on the CYD, the 4-inch Guition and the 10-inch, light and dark.
- On a real 10.1 inch board (JC8012P4A1 v3): the self test 10 of 10 with the standard theme, Synth and Paper, the same
  free memory (312 KB), no missed panel lines. The app image is 4.69 MB, 4.72 MB and 4.65 MB. A page turn takes 84 to
  96 ms, 102 to 116 ms with Synth and 96 to 109 ms with Paper: LVGL sets each tile's words twice where a theme
  arranges them. This was before the last corners (the robot card's keys, the calendar).
- 130 of 130 C++ tests, 1728 of 1728 editor tests, the package, icon and theme data checks.

## To do

- [ ] The preview's own tests (`sh web/wasm/test.sh`): 53 of the 57 lines are known to pass after the last rebuild.
      The run lost count of the other four; run the file whole.
- [ ] The history card with Paper on the 10-inch: the line "High" looks as if it touches the bar with the back key.
      Compare with the standard theme.
- [ ] `tools/preview.py` and `tools/store_image.py` of tessera-plugins on a theme's folder (TESSERA_TREE set to this
      branch): written, never run to the end.
- [ ] The Python tests whole, once, and `tools/check.sh` (only the tests near themes ran after the last changes).
- [ ] The self test of the host render (`tools/render/run.py`) with both themes on the small, the middle and the large
      screen.
- [ ] A real board of 4 MB with a theme on it: the CYD builds and fits (1,906,544 bytes with Synth, of 2,031,616), but
      no theme was ever flashed to one.
- [ ] A theme installed as a plugin from the app itself, on a real screen, start to end.
- [ ] A test for the room beside a letter in `tools/line_font.py`.
- [ ] Rebase on dev, rebuild the preview, and look at the sheets once more before the merge.
