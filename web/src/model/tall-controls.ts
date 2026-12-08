// Preview counterpart of tile_controls::keys_for/panel_available. These are
// display descriptions only; the firmware owns touch and Home Assistant actions. Home Assistant's feature bits by the names
// its source gives them (model/catalogue.ts, catalogue/_ha.json): none is counted by hand here.
import { bits, controlKeys as typeControls } from './catalogue';
type Attributes = Record<string, any>;
// `cp`: the key's glyph by its codepoint where the icon is not one of the add-on's control glyphs (a humidifier's modes).
export type ControlKey = { icon: string; primary?: boolean; disabled?: boolean; mode?: string; cp?: string };
export function controlKeys(domain: string, kind: string, state: string, a: Attributes, room = 3): ControlKey[] {
  const f = Number(a.supported_features || 0), keys: ControlKey[] = [];
  const add = (icon: string, disabled = false, primary = false) => keys.push({ icon, disabled, primary });
  if (kind === 'playback') {
    const media = (name: string) => f & bits('media_player', name);
    if (media('PREVIOUS_TRACK')) add('skip-previous');
    if (f & bits('media_player', 'PAUSE', 'PLAY')) add(state === 'playing' ? 'pause' : 'play', !media(state === 'playing' ? 'PAUSE' : 'PLAY'), true);
    if (media('NEXT_TRACK')) add('skip-next');
  } else if (kind === 'buttons' && domain === 'cover') {
    const sideways = ['curtain', 'awning', 'door', 'gate'].includes(a.device_class);
    // A cover that only assumes its state keeps open and close, as Home Assistant does (frontend data/cover.ts).
    const assumed = a.assumed_state === true;
    const open = !assumed && (typeof a.current_position === 'number' ? a.current_position >= 99.5 : state === 'open');
    const closed = !assumed && (typeof a.current_position === 'number' ? a.current_position <= .5 : state === 'closed');
    if (f & bits('cover', 'OPEN')) add(sideways ? 'arrow-expand-horizontal' : 'arrow-up', open && state !== 'closing');
    if (f & bits('cover', 'STOP')) add('stop');
    if (f & bits('cover', 'CLOSE')) add(sideways ? 'arrow-collapse-horizontal' : 'arrow-down', closed && state !== 'opening');
  } else if (kind === 'buttons' && domain === 'vacuum') {
    const vacuum = (...names: string[]) => f & bits('vacuum', ...names);
    if (state === 'cleaning' && (vacuum('PAUSE') || vacuum('TURN_OFF') && !vacuum('START'))) add('pause');
    else if (vacuum('START', 'TURN_ON')) add('play');
    if (vacuum('STOP')) add('stop');
    if (vacuum('RETURN_HOME')) add('home-map-marker');
  } else if (kind === 'buttons' && domain === 'timer') {
    add(state === 'active' ? 'pause' : 'play'); add('close');
  } else if (kind === 'stepper' && domain.endsWith('select')) {
    add('chevron-left', (a.options?.length || 0) < 2); add('chevron-right', (a.options?.length || 0) < 2);
  } else if (kind === 'mode') {
    keys.push(...barKeys(a, state, room, domain));
  }
  return keys;
}
const MODE_ICONS: Record<string, string> = { off: 'power', heat: 'fire', cool: 'snowflake', heat_cool: 'sun-snowflake-variant', auto: 'thermostat-auto', dry: 'water-percent', fan_only: 'fan' };
/** A humidifier's modes as Home Assistant draws them (humidifier/icons.json, tile_controls::humidifier_mode_icon): a mode
 * of the integration's own takes Home Assistant's default, circle-medium. */
const HUMIDIFIER_MODE_ICONS: Record<string, string> = { normal: 'F058E', eco: 'F032A', away: 'F0B53', boost: 'F14DE', comfort: 'F04B9',
  home: 'F02DC', sleep: 'F0904', auto: 'F18F2', baby: 'F068F' };
/** A water heater's operation modes as Home Assistant draws them (water_heater/icons.json, tile_controls::water_heater_mode_icon)
 * in the order its dialog lists them (WATER_MODE_ORDER); an integration's own come after and take circle-medium. */
const WATER_MODE_ICONS: Record<string, string> = { electric: 'F140B', gas: 'F1807', heat_pump: 'F1A45', eco: 'F032A', performance: 'F14DE', high_demand: 'F081F' };
/** Home Assistant's flag must go with a list, as its own cards ask (tile_controls::list_supported). */
const waterModes = (a: Attributes) => {
  const listed: string[] = Number(a.supported_features || 0) & bits('water_heater', 'OPERATION_MODE') && Array.isArray(a.operation_list) ? a.operation_list.slice(0, 8).map(String) : [];
  const named = Object.keys(WATER_MODE_ICONS);
  return [...named.filter((mode) => listed.includes(mode)), ...listed.filter((mode) => mode !== 'off' && !named.includes(mode))];
};
/** What is drawn with a thermostat's parts (tile_controls::thermostat), and which of them in degrees, its state its mode
 * (tile_controls::degrees): a thermostat and a water heater (firmware 0.72.0+). */
export const isDegrees = (domain: string) => domain === 'climate' || domain === 'water_heater';
export const isThermostat = (domain: string) => isDegrees(domain) || domain === 'humidifier';
export const humidifierModeIcon = (mode: string) => HUMIDIFIER_MODE_ICONS[mode] || 'F09DE';
/** Home Assistant's climate preset icons (climate/icons.json, tile_controls::climate_preset_icon); a custom preset takes circle-medium. */
const CLIMATE_PRESET_ICONS: Record<string, string> = { none: 'F015A', eco: 'F032A', away: 'F0B53', boost: 'F14DE', comfort: 'F04B9',
  home: 'F02DC', sleep: 'F0904', activity: 'F0D91' };
export const climatePresetIcon = (mode: string) => CLIMATE_PRESET_ICONS[mode] || 'F09DE';
/** Whether a thermostat's presets stand in for its modes (tile_controls::climate_uses_presets): fewer than two active HVAC modes and at least two presets. */
export function climateUsesPresets(a: Attributes, domain = 'climate'): boolean {
  if (domain !== 'climate' || !(Number(a.supported_features || 0) & bits('climate', 'PRESET_MODE'))) return false;
  const raw: unknown[] = Array.isArray(a.hvac_modes) ? a.hvac_modes.slice(0, 8) : [];
  const hvac = raw.filter((m) => String(m).toLowerCase() !== 'off').length;
  const presets: unknown[] = Array.isArray(a.preset_modes) ? a.preset_modes.slice(0, 8).filter((m) => String(m).length > 0 && String(m) !== 'none') : [];
  return hvac < 2 && presets.length >= 2;
}
/** The mode a thermostat is in (tile_controls::current_mode): a climate's state (or preset), a water heater's state, a humidifier's `mode` attribute. */
export const thermostatMode = (domain: string, state: string, a: Attributes) =>
  domain === 'humidifier' ? String(a.mode ?? '') : domain === 'water_heater' ? state : climateUsesPresets(a, domain) ? String(a.preset_mode ?? '') : String(state).toLowerCase();
/** A thermostat's mode bar (tile_controls::climate_bar_keys), for "Mode" and under the -/+ of "Temperature and mode":
 * heat and cool before the rest, never off (the tile's circle switches it), the mode it is in always among them; "…"
 * (the card) in the last place when they do not all fit, two modes rather than one and a "…" in a bar for two. None for
 * a device with fewer than two modes, or a bar with room for fewer than two. A humidifier's (firmware 0.42.0+) are its
 * available_modes in the order its integration lists them, the one in `mode` marked; a water heater's (firmware 0.72.0+)
 * its operation_list in Home Assistant's order; a single-mode thermostat with presets shows its preset_modes in the same way. */
export function barKeys(a: Attributes, state: string, room = 6, domain = 'climate'): ControlKey[] {
  const humidifier = domain === 'humidifier', presets = climateUsesPresets(a, domain);
  const source = humidifier ? a.available_modes : presets ? a.preset_modes : a.hvac_modes;
  const raw: unknown[] = Array.isArray(source) ? source.slice(0, 8) : [];
  const listed = raw.map((m) => (humidifier || presets ? String(m) : String(m).toLowerCase())).filter((m) => m.length > 0 && (!presets || m !== 'none'));
  const modes = humidifier || presets ? listed : domain === 'water_heater' ? waterModes(a) : ['heat', 'cool', 'heat_cool', 'auto', 'dry', 'fan_only'].filter((mode) => listed.includes(mode));
  room = Math.min(room, 6);
  if (modes.length < 2 || room < 2) return [];
  const more = modes.length > room, shown = !more ? modes.length : room === 2 ? 2 : room - 1;
  const pick = modes.slice(0, shown), current = thermostatMode(domain, state, a);
  if (modes.includes(current) && !pick.includes(current)) pick[pick.length - 1] = current;
  const keys: ControlKey[] = pick.map((mode) =>
    humidifier ? { icon: '', cp: humidifierModeIcon(mode), mode }
    : domain === 'water_heater' ? { icon: '', cp: WATER_MODE_ICONS[mode] || 'F09DE', mode }
    : presets ? { icon: '', cp: climatePresetIcon(mode), mode }
    : { icon: MODE_ICONS[mode] || 'fan', mode });
  if (more && shown < room) keys.push({ icon: 'dots-horizontal' });
  return keys;
}
// `range`: the screen draws a thermostat's range on its -/+ (its firmware's climate_range, 0.19.0+); an older one gets a
// thermostat with only a range without them (core.drawn_controls), and so does its picture here.
export function availableControl(domain: string, kind: string | null, state: string, a: Attributes, range = true, presets = true): string {
  // A cover that cannot tell whether it is open reports "unknown" and keeps its controls (Tile::available).
  if (!kind || ['unavailable', ''].includes(state) || (state === 'unknown' && domain !== 'cover')) return '';
  if (domain === 'cover') kind = coverPrimary(kind);
  const f = Number(a.supported_features || 0);
  if (['buttons', 'playback', 'mode'].includes(kind) || kind === 'stepper' && domain.endsWith('select'))
    return controlKeys(domain, kind, state, a).length ? kind : '';
  // Every other control is one of the type's own (the tile catalogue, model/catalogue.ts controlKeys), drawn where the
  // entity can do it (tile_controls::panel_available, has_control).
  if (!typeControls(domain).includes(kind)) return '';
  if (kind === 'brightness') return !a.supported_color_modes?.length || a.supported_color_modes.some((mode: string) => ['brightness', 'white', 'color_temp', 'hs', 'rgb', 'rgbw', 'rgbww', 'xy'].includes(mode)) ? kind : '';
  // A light's presets (tile_controls::panel_available): the keys where the tile has any, the slider of the pair at least.
  if (kind === 'presets' || kind === 'brightness_presets')
    return availableControl(domain, 'brightness', state, a) && (kind === 'brightness_presets' || presets) ? kind : '';
  if (kind === 'speed') return f & bits('fan', 'SET_SPEED') ? kind : '';
  if (kind === 'position') return f & bits('cover', 'SET_POSITION') ? kind : '';
  // A player's volume over its playback keys (runtime_tiles media_volume_selected): where its keys stand.
  if (kind === 'volume_playback') return controlKeys(domain, 'playback', state, a).length ? kind : '';
  if (kind === 'volume') return f & bits('media_player', 'VOLUME_SET', 'VOLUME_MUTE') ? kind : '';
  // A single temperature (feature 1) or a range with its chip (feature 2, firmware 0.19.0).
  // A humidifier's humidity between - and + (firmware 0.42.0+), whatever it reports.
  if ((kind === 'setpoint' || kind === 'setpoint_mode') && domain === 'water_heater') return f & bits('water_heater', 'TARGET_TEMPERATURE') ? kind : '';
  if (kind === 'setpoint' || kind === 'setpoint_mode')
    return domain !== 'climate' || f & bits('climate', 'TARGET_TEMPERATURE') || (f & bits('climate', 'TARGET_TEMPERATURE_RANGE') && range) ? kind : '';
  // A number's -/+ and slider, a humidifier's slider, a switch, a run key, and a robot's larger tile with its map, rooms
  // or routines (docs/VACUUM.md, "A larger tile"): the type having it is enough.
  if (['stepper', 'slider', 'toggle', 'run', 'map', 'rooms', 'routines', 'map_rooms'].includes(kind)) return kind;
  return '';
}

// Preserve the primary choice while toggling the additional slat group.
export const hasCoverTilt = (kind: string | null | undefined) => ['tilt', 'buttons_tilt', 'position_tilt'].includes(kind || '');
export const coverPrimary = (kind: string | null | undefined) => kind === 'tilt' ? 'none' : (kind || 'none').replace(/_tilt$/, '');
export const withCoverTilt = (primary: string, tilt: boolean) => tilt ? (primary === 'none' ? 'tilt' : primary + '_tilt') : primary;
export function coverTiltKind(state: string, a: Attributes): '' | 'position' | 'buttons' {
  if (['unavailable', ''].includes(state)) return '';
  const f = Number(a.supported_features || 0);
  return f & bits('cover', 'SET_TILT_POSITION') ? 'position' : f & bits('cover', 'OPEN_TILT', 'CLOSE_TILT', 'STOP_TILT') ? 'buttons' : '';
}
/** The slats' keys (tile_controls::cover_tilt_keys); `atHalf`: open at 50, closed at both ends (tilt_open). */
export function coverTiltKeys(a: Attributes, atHalf = false): ControlKey[] {
  const f = Number(a.supported_features || 0), value = a.current_tilt_position, known = typeof value === 'number';
  const open = known && (atHalf ? Math.abs(value - 50) <= .5 : value >= 99.5);
  const closed = known && (value <= .5 || (atHalf && value >= 99.5));
  return [
    ...(f & bits('cover', 'OPEN_TILT') ? [{ icon: 'blinds-open', disabled: open }] : []),
    ...(f & bits('cover', 'STOP_TILT') ? [{ icon: 'stop' }] : []),
    ...(f & bits('cover', 'CLOSE_TILT') ? [{ icon: 'blinds', disabled: closed }] : []),
  ];
}
