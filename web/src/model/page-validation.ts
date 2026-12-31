/** Canonical card and object checks. Choices are generated from Python's tables;
 * shared conformance fixtures keep the two document boundaries aligned.
 */
import { t } from '../i18n';
import { isWideSize } from './sizes';
import { TILE, ofType, taps as catalogueTaps } from './catalogue';
import { PLUGIN_LIST_MAX, PLUGIN_OPTION_MAX, PLUGIN_OPTIONS_BYTES, PLUGIN_TILE } from './plugins';
import { APPEARANCE_FIELDS, INTERACTION_FIELDS, KEY_APPEARANCE_FIELDS, KEY_INTERACTION_FIELDS } from './option-fields';
import rules from './page-rules.json';
import { cleanPreset, MAX as PRESETS_MAX } from './light-presets';
import type { Page, PageLayout, PageTile } from '../types';
import { allTiles } from './page-tiles';
import { climateParts, climatePartsChoice, isDegrees } from './tile-text';
import { hasSeconds } from './clock-faces';

const bytes = (s: string) => new TextEncoder().encode(s).length;
const matches = (pattern: RegExp, value: string) => value.match(pattern)?.[0] === value;
// A value as JSON with every object's keys in one order: two objects with the same keys and values are the same,
// whichever order they were written in (the add-on writes a preset's keys in an order of its own).
const canon = (value: unknown) => JSON.stringify(value, (_key, item) => item && typeof item === 'object' && !Array.isArray(item)
  ? Object.fromEntries(Object.entries(item).sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0))) : item);
function fail(key = 'fields'): never { throw new Error(t(`addon.errors.pages.${key}`)); }
export function fields(value: any, allowed: string[], required = allowed) {
  if (!value || typeof value !== 'object' || Array.isArray(value) || Object.keys(value).some(k => !allowed.includes(k)) ||
      required.some(k => !(k in value))) fail();
}
// A calendar card's choices (firmware 0.56.0), as the page document names them.
const CALENDAR_FIELDS = ['calendarStyle', 'calendarEntities', 'calendarPlaces', 'calendarWords', 'calendarHideWords', 'calendarAllDay',
  'calendarTentative', 'calendarPrivate', 'calendarAhead', 'calendarSoon', 'calendarStartView'] as const;
// A to-do card's choices (todo_feed.validate), as the page document names them.
const TODO_FIELDS = ['todoOrder', 'todoCompleted', 'todoDue', 'todoAdd', 'todoSuggest', 'todoClear'] as const;
// A sensor's meter (firmware 0.56.0, meter.validate), as the page document names it.
// How a cover is drawn (docs/COVERS.md): each key of the tile's appearance and the catalogue's choices for it.
const COVER_FIELDS = { coverKind: 'cover_kind', coverCloses: 'closes', coverLook: 'cover_look', coverFabric: 'fabric' } as const;
const METER_FIELDS = ['meterStyle', 'meterMin', 'meterMax', 'meterSegments', 'meterColors', 'meterThresholds'] as const;
/** The screen's own cards without a second line, whose `sub` and `sub_scroll` core.validate_layout drops: the map tile,
 * the energy card, the template tile, Used today and Solar today. */
export const NO_SECOND_LINE = ['screen.map', 'screen.energy', 'screen.text', 'screen.energy_today', 'screen.solar_today'];
const entity = (value: any, domains: string[]) => typeof value === 'string' && value.length <= 120 &&
  matches(/^[a-z0-9_]+\.[a-z0-9_]+$/, value) && domains.includes(value.split('.')[0]);
// Any icon's name: which ones a screen can draw is its own (docs/ICONS.md), and the add-on checks the name.
const icon = (value: any, none = false) => value === 'auto' || (none && value === 'none') || rules.icons.includes(value) || (typeof value === 'string' && /^[a-z0-9-]{1,80}$/.test(value));
// A plugin tile's options in their kept shape (the add-on's core.plugin_options): at most PLUGIN_OPTION_MAX, each a short text, a
// number, true/false, a pick {value, label}, or a list of up to 16 texts or picks (plugin API 0.12), together at most
// PLUGIN_OPTIONS_BYTES of JSON. Whether a value fits its option is the plugin's manifest's.
const pluginText = (value: any, empty = true) => typeof value === 'string' && (empty || value !== '') && [...value].length <= 64;
const pluginPick = (value: any) => !!value && typeof value === 'object' && !Array.isArray(value) &&
  Object.keys(value).every((k) => k === 'value' || k === 'label') && pluginText(value.value, false) && pluginText(value.label ?? '');
export function pluginOptionsShape(options: any): boolean {
  if (!options || typeof options !== 'object' || Array.isArray(options) || Object.keys(options).length > PLUGIN_OPTION_MAX) return false;
  for (const [key, value] of Object.entries(options)) {
    if (!/^[a-z][a-z0-9_]{0,31}$/.test(key)) return false;
    if (Array.isArray(value)) {
      if (value.length > PLUGIN_LIST_MAX || !value.every((item) => pluginText(item, false) || pluginPick(item))) return false;
    } else if (value && typeof value === 'object') {
      if (!pluginPick(value)) return false;
    } else if (typeof value === 'string') {
      if (!pluginText(value)) return false;
    } else if (!(typeof value === 'boolean' || (typeof value === 'number' && Number.isFinite(value)))) return false;
  }
  return bytes(JSON.stringify(options)) <= PLUGIN_OPTIONS_BYTES;
}
const finite = (value: any): boolean => typeof value === 'number' ? Number.isFinite(value) :
  Array.isArray(value) ? value.every(finite) : value && typeof value === 'object' ? Object.values(value).every(finite) : true;

// A page's sections (docs/PAGES.md "Sections"): the blocks. They hold no tiles: those are the page's.
function sectionShapes(page: Page) {
  if (page.sections !== undefined && !Array.isArray(page.sections)) fail();
  for (const section of page.sections ?? []) {
    // One of the page's own places (model/places.ts) has its kind and its block, the console its light besides.
    if (section.place !== undefined) {
      fields(section, ['id', 'place', 'light', 'placement'], ['id', 'place', 'placement']);
      if (!['console', 'widgets'].includes(section.place) || (section.light !== undefined && (typeof section.light !== 'boolean' || section.place !== 'console'))) fail();
    } else fields(section, ['id', 'title', 'icon', 'summary', 'contrast', 'contrastTiles', 'placement'], ['id', 'title', 'placement']);
    fields(section.placement, ['row', 'column', 'columns', 'rows']);
    if ((section.icon !== undefined && (section.icon === 'auto' || !icon(section.icon, false))) ||
        (section.summary !== undefined && !/^[a-z0-9_]+\.[a-z0-9_]+$/.test(String(section.summary)))) fail();
  }
}
function barShape(bar: Page['topbar'], plugins: boolean) {
  fields(bar, ['leading', 'title', 'trailing']);
  fields(bar.title, bar.title?.source === 'screen' ? ['source'] : ['source', 'text']);
  if (!Array.isArray(bar.leading) || !Array.isArray(bar.trailing)) fail();
  for (const control of bar.leading) fields(control, ['id', 'kind']);
  const seen = new Set<string>();
  for (const item of bar.trailing) {
    fields(item, ['id', 'type', 'entity', 'content', 'icon', 'show', 'item'], ['id', 'type']);
    let key: string;
    if (item.type === 'plugin' && plugins) {
      // A plugin's item (docs/PLUGINS.md): it says itself what it shows, with its words or as its icon alone (0.8).
      fields(item, ['id', 'type', 'item', 'content'], ['id', 'type', 'item']);
      if (!/^plugin:[a-z][a-z0-9_]*\.[a-z][a-z0-9_]*$/.test(String(item.item))) fail();
      if (item.content !== undefined && !rules.pluginContents.includes(String(item.content))) fail();
      key = JSON.stringify(['plugin', item.item]);
    } else if (rules.headerBuiltin.includes(item.type) || item.type === rules.headerLink) {
      fields(item, ['id', 'type']); key = item.type;
    } else if (item.type === rules.headerWifi || item.type === rules.headerBattery) {
      // The screen's own Wi-Fi item (firmware 0.38.0) and its battery (firmware 0.41.0): what each shows beside its
      // icon, and when.
      fields(item, ['id', 'type', 'content', 'show'], ['id', 'type']);
      const [contents, shows] = item.type === rules.headerWifi ? [rules.wifiContents, rules.wifiShows] : [rules.batteryContents, rules.batteryShows];
      if (!contents.includes(item.content ?? 'icon') || !shows.includes(item.show ?? 'always')) fail();
      key = JSON.stringify([item.type, item.content ?? 'icon', item.show ?? 'always']);
    } else {
      if (['content', 'show', 'icon'].some(key => key in item && typeof (item as any)[key] !== 'string')) fail();
      if (item.type !== 'entity' || !entity(item.entity, rules.headerDomains) ||
          !rules.headerContents.includes(item.content ?? 'state') || !rules.headerShows.includes(item.show ?? 'always') ||
          !icon(item.icon ?? 'auto', true) || (item.content === 'icon' && item.icon === 'none')) fail();
      key = JSON.stringify([item.type, item.entity, item.content ?? 'state', item.icon ?? 'auto', item.show ?? 'always']);
    }
    if (seen.has(key)) throw new Error(t('addon.errors.top_bar.twice'));
    seen.add(key);
  }
}
function buttonShape(tile: PageTile, pages: Set<string>) {
  // A button's presses, colour and alignment (the add-on's button.validate), or the presses of any other tile but a Go
  // to page tile and the bedside clock (button.validate_tile); its pages are pages of this layout.
  if (tile.interaction.button !== undefined) {
    if (tile.content.kind === 'builtin' && tile.content.name === 'button') validateButton(tile.interaction.button, pages);
    else {
      if (tile.content.kind === 'navigation' || (tile.content.kind === 'builtin' && tile.content.name === 'nightstand')) fail();
      validatePresses(tile.interaction.button, pages, tile.content.kind === 'entity');
      if (tile.interaction.button.tap && (tile.interaction.tap !== undefined || tile.interaction.action !== undefined)) fail('normalization');
    }
  } else if (tile.content.kind === 'builtin' && tile.content.name === 'button') fail();
}
function contentShape(content: PageTile['content'], plugins: boolean) {
  fields(content, ['kind', 'entityId', 'name', 'target', 'plugin', 'tile', 'options'], ['kind']);
  if (content.kind === 'entity') {
    fields(content, ['kind', 'entityId']);
    if (!entity(content.entityId, rules.domains)) throw new Error(t('addon.errors.layout.unsupported'));
  } else if (content.kind === 'builtin') {
    fields(content, ['kind', 'name']);
    if (!rules.builtins.includes(content.name)) fail();
  } else if (content.kind === 'navigation') {
    fields(content, ['kind', 'target']);
    fields(content.target, content.target?.kind === 'home' ? ['kind'] : ['kind', 'pageId']);
    if (!['home', 'page'].includes(content.target.kind)) fail();
  } else if (content.kind === 'plugin' && plugins) {
    // A plugin's tile type (design): a known plugin and tile, and options of plain values the manifest checks.
    fields(content, ['kind', 'plugin', 'tile', 'entityId', 'options'], ['kind', 'plugin', 'tile']);
    if (!/^[a-z0-9_]+$/.test(String(content.plugin)) || !/^[a-z0-9_]+$/.test(String(content.tile))) fail();
    if (content.entityId !== undefined && !/^[a-z0-9_]+\.[a-z0-9_]+$/.test(String(content.entityId))) fail();
    if (content.options !== undefined && !pluginOptionsShape(content.options)) fail();
  } else fail();
}
  // A bedside clock's keys (app 0.4.12): tiles without a place, at most three, only under the bedside clock.
function keyShapes({ children, content }: PageTile) {
  if (children !== undefined) {
    const holds = content.kind === 'builtin' ? (rules.keyHolders as Record<string, number>)[`screen.${content.name}`] : undefined;
    if (!Array.isArray(children) || !holds || children.length > holds) fail();
    for (const child of children) {
      fields(child, ['id', 'content', 'appearance', 'interaction']);
      fields(child.content, ['kind', 'entityId']);
      fields(child.appearance, ['label', ...KEY_APPEARANCE_FIELDS], ['label']);
      fields(child.interaction, KEY_INTERACTION_FIELDS, []);
      if (child.content.kind !== 'entity' || !entity(child.content.entityId, rules.keyDomains))
        throw new Error(t('addon.errors.layout.unsupported'));
    }
  }
}

// Plugin tiles and items are an experiment: the add-on accepts them only once it serves plugins (docs: the plugins
// proposal), which `plugins` says (the plugins store's pluginsEnabled, handed in with the grid, model/pages.ts).
export function validatePageShape(layout: PageLayout, plugins = false) {
  fields(layout, ['title', 'homePageId', 'pages']);
  // An empty title is a screen without one (firmware 0.17.0+): the top bar shows its home key alone.
  if (typeof layout.title !== 'string' || layout.title !== layout.title.trim() || bytes(layout.title) > 96)
    throw new Error(t('addon.errors.layout.title'));
  if (!Array.isArray(layout.pages)) fail();
  const ids = new Set(layout.pages.map((page) => page?.id));
  for (const page of layout.pages) {
    fields(page, ['id', 'navigation', 'topbar', 'tiles', 'icon', 'sections'], ['id', 'navigation', 'topbar', 'tiles']);
    sectionShapes(page);
    fields(page.navigation, ['excludeFromPagination', 'showInDock'], ['excludeFromPagination']);
    barShape(page.topbar, plugins);
    if (!Array.isArray(page.tiles)) fail();
    for (const tile of allTiles(page)) {
      fields(tile, ['id', 'content', 'placement', 'appearance', 'interaction', 'children'], ['id', 'content', 'placement', 'appearance', 'interaction']);
      fields(tile.placement, ['row', 'column', 'columns', 'rows']);
      fields(tile.appearance, ['label', 'presentation', ...APPEARANCE_FIELDS], ['label']);
      fields(tile.interaction, INTERACTION_FIELDS, []);
      buttonShape(tile, ids);
      contentShape(tile.content, plugins);
      keyShapes(tile);
    }
  }
}

const BUTTON_LOCALS = ['back', 'home', 'standby', 'settings'], TILE_LOCALS = ['card', 'toggle', 'none'];
const ACTION_NAME = /^[a-z0-9_]+\.[a-z0-9_]+$/;
const TARGET_KEYS = ['entity_id', 'device_id', 'area_id', 'floor_id', 'label_id'];
function validatePress(press: any, pages: Set<string>, locals = BUTTON_LOCALS) {
  if (!press || typeof press !== 'object' || Array.isArray(press) || !Object.keys(press).length) fail('button');
  fields(press, ['action', 'target', 'data', 'local', 'page'], []);
  if (press.action !== undefined) {
    if (typeof press.action !== 'string' || press.action.length > 64 || !ACTION_NAME.test(press.action)) throw new Error(t('addon.errors.tap_action.choose'));
    if (press.target !== undefined && (typeof press.target !== 'string' || press.target.length > 120 || !ACTION_NAME.test(press.target))) fail('target');
    if (press.data !== undefined) {
      if (!press.data || typeof press.data !== 'object' || Array.isArray(press.data) || Object.keys(press.data).length > 16)
        throw new Error(t('addon.errors.tap_action.fields_max', { n: 16 }));
      for (const key of Object.keys(press.data))
        if (!/^[a-z0-9_]{1,32}$/.test(key) || TARGET_KEYS.includes(key)) throw new Error(t('addon.errors.tap_action.field_not_allowed', { field: key }));
    }
  } else if (press.target !== undefined || press.data !== undefined) fail('button');
  if (press.local !== undefined && (!locals.includes(press.local) || (TILE_LOCALS.includes(press.local) && press.action !== undefined))) fail('button');
  if (press.page !== undefined && (!pages.has(press.page) || press.local !== undefined)) throw new Error(t('addon.errors.pages.page_missing'));
  if (press.action === undefined && press.local === undefined && press.page === undefined) fail('button');
}
// The presses of a tile that is no button: at least one, and none of a button's look.
function validatePresses(button: any, pages: Set<string>, own: boolean) {
  if (!button || typeof button !== 'object' || Array.isArray(button)) fail('button');
  fields(button, ['tap', 'hold', 'ask'], []);
  if (button.tap === undefined && button.hold === undefined) fail('button');
  const locals = [...BUTTON_LOCALS, ...(own ? TILE_LOCALS : ['none'])];
  for (const press of [button.tap, button.hold]) if (press !== undefined) validatePress(press, pages, locals);
  if (button.ask !== undefined && (button.ask !== true || !button.tap || button.tap.local === 'none')) fail('normalization');
}
function validateButton(button: any, pages: Set<string>) {
  if (!button || typeof button !== 'object' || Array.isArray(button)) fail('button');
  fields(button, ['tap', 'hold', 'ask', 'color', 'bold', 'align', 'size', 'icon_size', 'image'], ['tap']);
  validatePress(button.tap, pages);
  if (button.hold !== undefined) validatePress(button.hold, pages);
  if (button.ask !== undefined && button.ask !== true) fail('normalization');
  if (button.bold !== undefined && (button.bold !== true || button.color === undefined || (rules.buttonPure as string[]).includes(button.color))) fail('normalization');
  if (button.color !== undefined && !(rules.buttonColors as string[]).includes(button.color)) fail('color');
  if (button.align !== undefined && !['left', 'right'].includes(button.align)) fail('align');
  if (button.size !== undefined && !['s', 'm', 'l', 'xl'].includes(button.size)) fail('size');
  if (button.icon_size !== undefined && button.icon_size !== 'l') fail('size');
  if (button.image !== undefined && (typeof button.image !== 'string' || !/^[0-9a-f]{16}$/.test(button.image))) fail('image');
}

/** A card as its checks read it: its look, what a finger does, and whose it is. */
type Card = { a: PageTile['appearance']; i: PageTile['interaction']; domain: string; entityId: string };
// A light's presets (light_presets.validate): at most four on a light, none stored empty; their brightness shown only when true.
function checkPresets({ i, domain }: Card) {
  if (i.presets !== undefined && (domain !== 'light' || !Array.isArray(i.presets) || !i.presets.length || i.presets.length > PRESETS_MAX
    || i.presets.some((p) => canon(cleanPreset(p)) !== canon(p)))) fail('normalization');
  if (i.preset_levels !== undefined && (domain !== 'light' || i.preset_levels !== true)) fail('normalization');
}

// How a live picture fills a taller card (app 0.3.8): only with the live picture, and a default is never stored.
function checkPicture({ a }: Card) {
  for (const [key, choices] of Object.entries(rules.picture) as [('fit' | 'overlay'), string[]][])
    if (a[key] !== undefined && ((a.display !== 'live' && !(key === 'overlay' && a.display === 'map')) || !choices.includes(a[key]!) || a[key] === choices[0])) fail('normalization');
}

// How the energy card shows power along a line: the energy card's own, the default (dots) never stored.
function checkOwnCards({ a, entityId }: Card) {
  if (a.energyFlow !== undefined && (entityId !== 'screen.energy' || !rules.energyFlow.includes(a.energyFlow) || a.energyFlow === rules.energyFlow[0])) fail('normalization');
  // A clock's seconds: true on a face that has them (catalogue/screen.yaml `clock`), never stored otherwise.
  if (a.clockSeconds !== undefined && (entityId !== 'screen.clock' || a.clockSeconds !== true || !hasSeconds(a.display))) fail('normalization');
  // The template tile's template (text_tile.validate): text, not empty, at most 4000 characters, on that tile only.
  if (a.textTemplate !== undefined && (entityId !== 'screen.text' || typeof a.textTemplate !== 'string' || !a.textTemplate.trim() || a.textTemplate.length > 4000)) fail('normalization');
}

// A map card (app 0.4.33): its framing and distance, defaults never stored, and who rides along beside its person.
function checkMap({ a, entityId }: Card) {
  const map = ofType('person')?.map;
  for (const [value, choices] of [[a.mapFraming, map?.framing ?? []], [a.mapDistance, map?.distance ?? []], [a.mapFollow, map?.follow ?? []],
    [a.mapMarkers, map?.markers ?? []], [a.mapNames, map?.names ?? []], [a.mapZones, map?.zones ?? []], [a.mapStreets, map?.streets ?? []],
    [a.mapLook, map?.look ?? []]] as [string | undefined, string[]][])
    if (value !== undefined && (a.display !== 'map' || !choices.includes(value) || value === choices[0])) fail('normalization');
  // The map tile (app 0.4.36) is a map, follows everyone or whom it lists, and alone has the choice.
  const mapTile = entityId === 'screen.map';
  if (mapTile && a.display !== 'map') fail('normalization');
  if (a.mapFollow !== undefined && !mapTile) fail('normalization');
  if (a.mapEntities !== undefined) {
    const list = a.mapEntities;
    if (a.display !== 'map' || !Array.isArray(list) || !list.length) fail('normalization');
    if (list.length > (map?.max ?? 8) - (mapTile ? 0 : 1) || new Set(list).size !== list.length ||
        list.some((id) => typeof id !== 'string' || !matches(/^[a-z0-9_]+\.[a-z0-9_]+$/, id) || !(map?.with ?? []).includes(id.split('.')[0]) || id === entityId)) fail();
  }
}

// A calendar card (firmware 0.56.0), as calendar_feed.validate checks it: its own choices, a default never stored.
function checkCalendar({ a, domain, entityId }: Card) {
  if (!CALENDAR_FIELDS.some((key) => a[key] !== undefined)) return;
  if (domain !== 'calendar') fail('normalization');
  const cal = rules.calendar;
  if (a.calendarStyle !== undefined && (!cal.styles.includes(a.calendarStyle) || a.calendarStyle === cal.styles[0])) fail('normalization');
  if (a.calendarStartView !== undefined && (!cal.startViews.includes(a.calendarStartView) || a.calendarStartView === cal.startViews[0])) fail('normalization');
  for (const [list, most, test] of [[a.calendarEntities, cal.calendars, (v: string) => matches(/^calendar\.[a-z0-9_]+$/, v) && v !== entityId && bytes(v) <= 128],
    [a.calendarPlaces, cal.words, (v: string) => bytes(v) <= 48], [a.calendarWords, cal.words, (v: string) => bytes(v) <= 48],
    [a.calendarHideWords, cal.words, (v: string) => bytes(v) <= 48]] as [unknown, number, (v: string) => boolean][]) {
    if (list === undefined) continue;
    if (!Array.isArray(list) || !list.length || list.length > most || new Set(list).size !== list.length ||
        list.some((v) => typeof v !== 'string' || !v.trim() || v !== v.trim() || !test(v))) fail('normalization');
  }
  for (const [value, fallback] of [[a.calendarAllDay, true], [a.calendarTentative, true], [a.calendarPrivate, false]] as [unknown, boolean][])
    if (value !== undefined && (typeof value !== 'boolean' || value === fallback)) fail('normalization');
  const whole = (value: unknown, least: number, most: number) => typeof value === 'number' && Number.isInteger(value) && value >= least && value <= most;
  if (a.calendarAhead !== undefined && (!whole(a.calendarAhead, 1, cal.ahead[1]) || a.calendarAhead === cal.ahead[0])) fail('normalization');
  if (a.calendarSoon !== undefined && (!whole(a.calendarSoon, 1, 120))) fail('normalization');
}

// A to-do card, as todo_feed.validate checks it: its own choices, a default never stored.
function checkTodo({ a, domain }: Card) {
  if (!TODO_FIELDS.some((key) => a[key] !== undefined)) return;
  if (domain !== 'todo') fail('normalization');
  if (a.todoOrder !== undefined && (!rules.todo.orders.includes(a.todoOrder) || a.todoOrder === rules.todo.orders[0])) fail('normalization');
  for (const value of [a.todoCompleted, a.todoDue, a.todoAdd, a.todoSuggest, a.todoClear])
    if (value !== undefined && value !== false) fail('normalization');
}

// How a cover is drawn (core.validate_layout): its own choices, and what it does by itself never stored.
function checkCover({ a, domain }: Card) {
  for (const [key, option] of Object.entries(COVER_FIELDS) as [keyof typeof COVER_FIELDS, 'cover_kind' | 'closes' | 'cover_look' | 'fabric'][]) {
    if (a[key] === undefined) continue;
    const choices = ofType(domain)?.drawn?.[option];
    if (!choices?.includes(a[key]!)) fail();
    if (a[key] === choices![0]) fail('normalization');
  }
}

// A sensor's meter (firmware 0.56.0), as meter.validate checks it: with the meter alone, a default never stored.
function checkMeter({ a }: Card) {
  if (!METER_FIELDS.some((key) => a[key] !== undefined)) return;
  const m = rules.meter, number = (value: unknown) => typeof value === 'number' && Number.isFinite(value) && Math.abs(value) <= 1e9;
  if (a.display !== 'meter') fail('normalization');
  if (a.meterStyle !== undefined && (!m.styles.includes(a.meterStyle) || a.meterStyle === m.styles[0])) fail('normalization');
  if ((a.meterMin !== undefined || a.meterMax !== undefined) && !(number(a.meterMin) && number(a.meterMax) && a.meterMin! < a.meterMax!)) fail();
  const segments = a.meterSegments ?? 1;
  if (a.meterSegments !== undefined && (!m.segments.includes(a.meterSegments) || a.meterSegments === 1)) fail('normalization');
  const defaults = (m.defaultColors as Record<string, string[]>)[String(segments)];
  if (a.meterColors !== undefined && (!Array.isArray(a.meterColors) || a.meterColors.length !== segments || a.meterColors.some((name) => !(name in m.colors)))) fail();
  if (a.meterColors !== undefined && defaults && a.meterColors.join() === defaults.join()) fail('normalization');
  const values = a.meterThresholds;
  if (values !== undefined && (!Array.isArray(values) || !values.length || values.length !== segments - 1 || !values.every(number) ||
      values.some((value, i) => i > 0 && values[i - 1] >= value))) fail();
}

// A favourite (app 0.4.42): what it plays and its speaker, and its own shuffle and repeat (app 0.4.84), with the
// favourite alone.
function checkFavorite({ a, i }: Card) {
  if ((i.play !== undefined || i.speaker !== undefined || i.shuffle !== undefined || i.repeat !== undefined) && a.display !== 'favorite') fail('normalization');
  if (i.shuffle !== undefined && !rules.favoriteShuffles.includes(i.shuffle)) fail();
  if (i.repeat !== undefined && !rules.favoriteRepeats.includes(i.repeat)) fail();
  if (i.play !== undefined && (typeof i.play !== 'object' || !i.play || typeof i.play.id !== 'string' || typeof i.play.type !== 'string' || typeof i.play.title !== 'string')) fail();
  if (i.speaker !== undefined && (typeof i.speaker !== 'string' || !i.speaker.trim() || bytes(i.speaker) > 48)) fail();
}

// The line under a name: none, words of its own, an attribute, or a thermostat's parts.
function checkSubtitle({ a, entityId }: Card) {
  const sub = a.subtitle;
  if (sub === undefined) return;
  if (typeof sub !== 'string' || bytes(sub) > 96 || sub === 'auto' ||
      !(sub === 'none' || (sub.startsWith('text:') && sub.length > 5 && !sub.includes('\n')) || matches(/^attr:[a-z_0-9]+$/, sub) ||
        // A thermostat's own line names its parts, in the order the screen says them (core.validate_layout).
        (sub.startsWith('show:') && isDegrees(entityId.split('.')[0]) && climatePartsChoice(climateParts(sub, entityId.split('.')[0])) === sub)) ||
      (sub.startsWith('text:') && (!sub.slice(5).trim() || sub.slice(5) !== sub.slice(5).trim()))) fail('normalization');
}

/** Whether a tile is of a kind that can take the page over: a plugin's (its manifest says more), or a player, which a
 * favourite is not. */
export const takesPage = (entity: string, display?: unknown) =>
  PLUGIN_TILE.test(entity) || (entity.startsWith('media_player.') && display !== 'favorite');

/** Refuses a card the add-on would refuse or still change (core.validate_layout): what goes for every tile here, then each
 * kind's own choices. */
export function validateCardOptions(tile: PageTile, entityId: string, size: string) {
  const a = tile.appearance, i = tile.interaction, domain = entityId.split('.')[0], card: Card = { a, i, domain, entityId };
  if ('presentation' in a && typeof a.presentation !== 'string') fail('size');
  // A name too long for the screen says so (app 0.4.1): emoji and accents count their bytes, not their letters.
  if (typeof a.label === 'string' && bytes(a.label) > 80) throw new Error(t('addon.errors.layout.tile_name'));
  if (typeof a.label !== 'string' || a.label !== a.label.trim()) fail('normalization');
  // The map tile (app 0.4.36) is a map and nothing else.
  const displays = entityId === 'screen.map' ? ['map'] : (rules.displays as Record<string, string[]>)[domain] || ['standard', 'watch'];
  const controls = ['none', ...((rules.controls as Record<string, string[]>)[domain] || [])];
  // Taking the page over: a tile that can over the whole page, stored only when it does not (option_rules.py).
  if (a.takeover !== undefined && (a.takeover !== false || size !== 'full' || !takesPage(entityId, a.display))) fail('normalization');
  // Every choice from the tile catalogue (model/catalogue.ts): a type's taps, its guards, the hours a graph shows.
  for (const [value, choices] of [[a.display, displays], [a.background, rules.backgrounds], [a.historyHours, TILE.history_hours],
    // A plugin's tap action (plugin:<plugin>.<action>, docs/PLUGINS.md) goes on any tile, as the add-on takes it
    // (core.validate_layout): which tiles it suits is its manifest's, and a screen without the plugin does nothing.
    [PLUGIN_TILE.test(String(i.tap ?? '')) ? undefined : i.tap, catalogueTaps(domain)], [i.inline, ['none', 'slider']], [i.controls, controls],
    [i.guard, ofType(domain)?.guards ?? []], [i.tilt_open, ofType(domain)?.tilt_open ?? []]] as [any, any[]][])
    if (value !== undefined && !choices.includes(value)) fail();
  // Where a cover's slats stand open (core.validate_layout): Home Assistant's 100, the default, is never stored.
  if (i.tilt_open !== undefined && i.tilt_open === ofType(domain)?.tilt_open?.[0]) fail('normalization');
  // A lock's first guard (Ask first) is what no guard means: core.validate_layout drops it, so it is never stored.
  if (i.guard !== undefined && i.guard === ofType(domain)?.guards?.[0]) fail('normalization');
  // A card without a second line keeps none, and no way for one to roll (core.validate_layout drops both).
  if (NO_SECOND_LINE.includes(entityId) && (a.subtitle !== undefined || a.subtitleScroll !== undefined)) fail('normalization');
  // A button keeps its own tap and hold, none of a tile's face, slider, controls, action or guard (core.validate_layout).
  if (entityId === 'screen.button' && [a.display, a.historyHours, i.inline, i.controls, i.action, i.guard].some((value) => value !== undefined)) fail('normalization');
  if (a.icon !== undefined && !icon(a.icon)) fail();
  if (rules.wideOnly.includes(a.display || '') && !isWideSize(size)) fail('normalization');
  if (tile.content.kind === 'navigation' && (size === 'full' || a.display !== undefined || i.inline !== undefined ||
      i.controls !== undefined || a.historyHours !== undefined)) fail('normalization');
  if (i.tap === 'toggle' && domain === 'screen') fail();
  if (i.inline === 'slider' && (!ofType(domain)?.inline || a.display === 'watch')) fail();
  if (a.refresh !== undefined && (a.display !== 'live' || !rules.refresh.includes(a.refresh))) fail('normalization');
  // A name and a second line that roll are the default; only "off" is kept (core.validate_layout).
  if ((a.labelScroll !== undefined && a.labelScroll !== 'off') || (a.subtitleScroll !== undefined && a.subtitleScroll !== 'off')) fail('normalization');
  if (i.tap === 'action') {
    if (domain === 'screen') fail();
    const action = i.action;
    fields(action, ['action', 'data'], ['action']);
    if (!action || typeof action.action !== 'string' || action.action.length > 64 || !matches(/^[a-z0-9_]+\.[a-z0-9_]+$/, action.action)) fail();
    const data = action.data ?? {};
    fields(data, Object.keys(data), []);
    if (!finite(data) || Object.keys(data).length > 8 || (action.data !== undefined && !Object.keys(data).length)) fail('normalization');
    const strings: string[][] = [], templates: string[][] = [];
    for (const [key, value] of Object.entries(data)) {
      if (!matches(/^[a-z0-9_]{1,32}$/, key) || ['entity_id', 'device_id', 'area_id', 'floor_id', 'label_id'].includes(key)) fail();
      // As core.action_for_screen writes it: JSON with ensure_ascii=False, so é counts its two UTF-8 bytes (app 0.4.1).
      const serialized = JSON.stringify(JSON.stringify(value));
      const text = typeof value === 'string' ? value : `{{ ${serialized} | from_json }}`;
      if (bytes(text) > 400) fail();
      (typeof value === 'string' ? strings : templates).push([key, text]);
    }
    if (bytes(JSON.stringify({ s: action.action, ...(strings.length ? { d: strings } : {}), ...(templates.length ? { t: templates } : {}) })) > 800) fail();
  } else if (i.action !== undefined) fail('normalization');
  for (const check of [checkPresets, checkPicture, checkOwnCards, checkMap, checkCalendar, checkTodo, checkCover, checkMeter, checkFavorite, checkSubtitle]) check(card);
}
