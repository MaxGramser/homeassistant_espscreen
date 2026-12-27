// A tile's options as a page document names them: how it looks (`appearance`) and what a finger does (`interaction`). The
// names are the add-on's (page_layout.APPEARANCE and INTERACTION), generated into page-rules.json, so a new option is one
// line there. What the document holds, what the editor checks before a save and the tile an edit works on all go by them.
import type { PageTile, TileOptions } from "../types";
import rules from "./page-rules.json";

type Look = Omit<PageTile["appearance"], "label">;
type Names = Record<string, string>;
const { appearance, interaction, keyAppearance, keyInteraction } = rules.fields as Record<keyof typeof rules.fields, Names>;
export const APPEARANCE_FIELDS = Object.keys(appearance), INTERACTION_FIELDS = Object.keys(interaction);
export const KEY_APPEARANCE_FIELDS = Object.keys(keyAppearance), KEY_INTERACTION_FIELDS = Object.keys(keyInteraction);

/** The fields of `names` that `options` has, by the document's names. The values are the options' own, not copies. */
const named = (names: Names, options: TileOptions) =>
  Object.fromEntries(Object.entries(names).filter(([, option]) => options[option] !== undefined).map(([field, option]) => [field, options[option]]));
const flat = (names: Names, part: object) =>
  Object.fromEntries(Object.entries(part).filter(([field, value]) => names[field] && value !== undefined).map(([field, value]) => [names[field], value]));

/** A tile's options as its document keeps them, and back. */
export const lookOfOptions = (options: TileOptions): Look => named(appearance, options);
export const pressOfOptions = (options: TileOptions): PageTile["interaction"] => named(interaction, options);
export const optionsOf = (tile: Pick<PageTile, "appearance" | "interaction">): TileOptions =>
  ({ ...flat(interaction, tile.interaction), ...flat(appearance, tile.appearance) });
/** The same for a key under a bedside clock, which keeps less. */
export const keyLookOf = (options: TileOptions): Look => named(keyAppearance, options);
export const keyPressOf = (options: TileOptions): PageTile["interaction"] => named(keyInteraction, options);
export const keyOptionsOf = (key: { appearance: object; interaction: object }): TileOptions =>
  ({ ...flat(keyAppearance, key.appearance), ...flat(keyInteraction, key.interaction) });
