export type FirmwarePreviewModule = {
  _preview_init(width: number, height: number, dpi: number, columns: number, rows: number): number;
  // The room for the fonts of a profile (load.ts), before _preview_init.
  _preview_fonts(key: number, size: number): number;
  // A board without pictures (firmware 0.46.0); a build from before has no such export.
  _preview_pictures?(on: number): void;
  // The inks of a glass of e-paper (docs/PAPER.md), before _preview_init; a build from before has no such export.
  _preview_inks?(inks: number): number;
  // Its theme (docs/THEMES.md) is said by name (preview_theme); the room for its letters, before _preview_init.
  _preview_theme_fonts?(size: number): number;
  // The screen's Dark mode (app 0.4.86).
  _preview_dark?(on: number): void;
  _preview_settings?(message: number): void;
  _preview_extras?(message: number): void;
  _preview_settings_controls?(on: number): void;
  _preview_next_setting?(): number;
  _preview_time(milliseconds: number, epoch: number, offset: number): void;
  _preview_touch(x: number, y: number, pressed: number): void;
  _preview_cancel(): void;
  // One step: 1 when something on the glass was drawn anew.
  _preview_render(): number;
  _preview_frame(): number;
  // The screensaver the app described last (op `saver`) on the glass, or away again.
  _preview_saver(on: number): number;
  _preview_page(): number;
  // Another page on the glass, as a swipe brings it (the editor reads a page's cards from the frame).
  _preview_show?(page: number): number;
  // How many pages keep their cards while another is on the glass (docs/KEPT_PAGES.md), and the page around its cards as
  // one number, another when it looks different. A build from before has neither.
  _preview_keep_pages?(pages: number): void;
  _preview_glass?(): number;
  // 1: names and lines too long for their room stand still at their beginning, 0: they roll by, as on a screen.
  _preview_still?(on: number): void;
  _preview_image_buffer(id: number, size: number): number;
  _preview_image_ready(id: number, success: number): number;
  ccall(name: string, returns: string | null, types: string[], args: unknown[]): any;
  HEAPU8: Uint8Array;
  // A plugin's own code (load.ts): its module is written into the preview's file system and loaded from there.
  FS?: { writeFile(path: string, data: Uint8Array): void };
  loadDynamicLibrary?(path: string, flags: { loadAsync: boolean; global: boolean; nodelete: boolean }): Promise<unknown>;
  // The plugins whose module this preview loaded (load.ts), started after _preview_init (startPlugins).
  plugins?: { id: string; path: string }[];
};
declare const createModule: (options?: Record<string, unknown>) => Promise<FirmwarePreviewModule>;
export default createModule;
