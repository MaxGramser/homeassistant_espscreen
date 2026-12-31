// The room a page's sections take from the cards inside them (docs/PAGES.md "Sections", model/sections.ts): DevicePage
// provides it, a card and an empty cell take their margins from it, so the mockup lays a page out with sections the way
// the glass does (module_sections.h place). The page's rows stay what they are. Without a page around it (the overview,
// a card carried in a drag), a card stands in its plain cell.
import { inject, type ComputedRef, type InjectionKey } from "vue";
import type { SectionBlock } from "../types";

export type CellMargins = { left: number; right: number; top: number; bottom: number };
export type SectionGrid = {
  // The margins, in glass pixels, of a card of `columns` x `rows` at (`column`, `row`) of the page: the panel's padding at
  // a section's sides, and the header and padding its section takes from its rows (negative where a card reaches into
  // the gap below its cell).
  margins(column: number, row: number, columns: number, rows: number): CellMargins;
  // Whether a cell there stands in a section whose tiles follow its contrast: its outline is in the other look.
  otherLook(column: number, row: number, columns: number, rows: number): boolean;
  // An instrument's place on its console: they share its block evenly, whatever their cells (model/places.ts ringOf).
  ring?(column: number, row: number): Record<string, string> | null;
};
export const NO_MARGINS: CellMargins = { left: 0, right: 0, top: 0, bottom: 0 };
export const PLAIN_GRID: SectionGrid = { margins: () => NO_MARGINS, otherLook: () => false };
export const SECTION_GRID: InjectionKey<ComputedRef<SectionGrid>> = Symbol("section-grid");
// A card shown by itself for a page's place (LibrarySample.vue): the place's block, which it is drawn in and fills.
export const SAMPLE_PLACE: InjectionKey<ComputedRef<SectionBlock | undefined>> = Symbol("sample-place");
export const WHOLE_GRID: SectionGrid = { ...PLAIN_GRID, ring: () => ({ gridColumn: "1 / -1", gridRow: "1 / -1" }) };
export const useSectionGrid = () => inject(SECTION_GRID, null);
