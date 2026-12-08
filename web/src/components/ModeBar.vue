<script setup lang="ts">
// A thermostat's mode bar in the editor's mockup, as the screen draws it (firmware 0.19.0, runtime_tiles draw_mode_bar):
// for "Mode" and under the -/+ of "Temperature and mode" alike. The same modes (barKeys, tile_controls::climate_bar_keys)
// and as many as the same room holds (modeBar, climate_tile::bar_room), in the glass pixels this mockup stands for;
// the mode it is in filled in Home Assistant's colour for it, and its word beside each icon where every segment has
// room for its own. A humidifier (firmware 0.42.0+) has the same bar for its own modes: Home Assistant's icon and word
// for each (tile_controls::humidifier_mode_icon and humidifier_mode_text), the one in its `mode` filled blue.
import { computed } from "vue";
import theme from "virtual:esp-screens-theme";
import { te } from "../i18n";
import { glyph } from "../model/topbar";
import { barKeys, climateUsesPresets, thermostatMode } from "../model/tall-controls";
import { thermostatModeColor } from "../model/tile-palette";
import { cardContent, grownKey, restContent, modeBar, uiScale } from "../model/ui-scale";
import { useRegionStore } from "../stores/region";
import { useInventoryStore } from "../stores/inventory";
import { useCanvasStore } from "../stores/canvas";
import { useDocumentStore } from "../stores/document";

const region = useRegionStore();
const inv = useInventoryStore();
const canvas = useCanvasStore();
const doc = useDocumentStore();

// `columns`: how many of the page's columns the card spans. `mode`: the entity's state; `domain`: climate, humidifier or water_heater.
// `fit`: the room and width a thermostat's controls gave the bar under its number (climate_tile::layout, model/tall-layout.ts).
const props = withDefaults(defineProps<{ a: Record<string, any>; mode: string; place: "row" | "tall" | "full"; columns: number; domain?: string;
  fit?: { room: number; width: number } | null; room?: { width: number; height: number } | null }>(), { domain: "climate", fit: null, room: null });
const glass = computed(() => Number(canvas.deviceStyle["--glass"]) || 1);
// The room the glass gives the bar: every cell after the name's on a card of one row, the card's content on a taller one
// or the page (runtime_tiles layout_panel), from the board's own spacing.
const bar = computed(() => {
  const shape = doc.screenShape, across = doc.documentGrid?.columns ?? shape.columns;
  const reach = props.place === "row" ? restContent(shape, across, props.columns) : cardContent(shape, across, props.place === "full" ? across : props.columns);
  const found = modeBar(shape, props.place, reach, barKeys(props.a, props.mode, 6, props.domain).length);
  // On large glass the bar grows taller with its card (ui::grown_key), never a mode fewer: its segments stay counted at
  // the look's finger (layout_panel). `room` is the card's content; a thermostat's own bar takes its key from `fit`.
  const finger = props.room && props.place !== "full" ? grownKey(shape, found.finger, props.room.height, props.place === "row" ? reach : Math.min(reach, uiScale(shape).px(uiScale(shape).compact ? 620 : 740)), props.place === "tall") : found.finger;
  return props.fit ? { ...found, finger, room: props.fit.room, width: props.fit.width } : { ...found, finger };
});
const keys = computed(() => barKeys(props.a, props.mode, bar.value.room, props.domain));
const presets = computed(() => climateUsesPresets(props.a, props.domain));
const off = computed(() => ["off", "", "unknown", "unavailable"].includes(props.mode.toLowerCase()));
const current = computed(() => (presets.value && off.value ? "" : thermostatMode(props.domain, props.mode, props.a)));
const formatSetting = (raw: string) => raw.replace(/_/g, " ").replace(/^[a-z]/, (ch) => ch.toUpperCase());
// A humidifier's, water heater's, or custom climate preset mode keeps its name (tile_controls::thermostat_mode_text).
const word = (mode?: string) => {
  if (!mode) return "";
  const group = props.domain === "humidifier" ? "humidifier_mode" : presets.value ? "climate_preset" : props.domain;
  const key = `screen.ha.${group}.${mode}`;
  if (te(key)) return region.screenText(key);
  return presets.value ? formatSetting(mode) : props.domain === "climate" ? "" : props.domain === "water_heater" && mode === "on" ? region.screenText("screen.ha.on") : mode;
};
// Words where every segment has room for its icon, a gap and its word (runtime_tiles draw_mode_bar), measured with
// the board's own sizes: its key icons and the card's value line.
const words = computed(() => {
  const { width, inset } = bar.value, shape = doc.screenShape;
  if (!width || !keys.value.length) return false;
  const { large, px } = uiScale(shape), fonts = ("fonts" in shape ? shape.fonts : undefined) || {};
  const segment = (width - 2 * inset) / keys.value.length, icon = Math.round((fonts.icon_mini ?? (large ? 26 : 18)) * 1.172);
  const text = fonts.sublabel ?? (large ? 16 : 11);
  return keys.value.every((k) => !k.mode || segment >= icon + px(large ? 26 : 14) + word(k.mode).length * 0.55 * text);
});
// The colours of draw_mode_bar and mode_segment, from the firmware's table: the track, a mode's ink (another key's is
// muted) and the ink on the mode it is in.
const hex = (role: string) => `#${theme.roles[role].light.toString(16).padStart(6, "0")}`;
const TRACK = hex("TRACK"), SLATE = hex("SLATE"), MUTED = hex("MUTED"), ON_ACCENT = hex("ON_ACCENT");
const icons = computed(() => inv.inventory.icons?.controls || {});
const icon = (k: { icon: string; cp?: string }) => (k.cp ? glyph(k.cp) : icons.value[k.icon] ? glyph(icons.value[k.icon]) : "");
// The board's sizes in the mockup's pixels: the bar, its inset, its icons and its words.
const style = computed(() => {
  const shape = doc.screenShape, { large } = uiScale(shape), fonts = ("fonts" in shape ? shape.fonts : undefined) || {}, g = glass.value;
  const sizes = { "--icon": `${((fonts.icon_mini ?? (large ? 26 : 18)) * g).toFixed(2)}px`, "--word": `${((fonts.sublabel ?? (large ? 16 : 11)) * g).toFixed(2)}px` };
  if (!bar.value.width) return sizes;
  return { ...sizes, width: `${(bar.value.width * g).toFixed(2)}px`, height: `${(bar.value.finger * g).toFixed(2)}px`, padding: `${(bar.value.inset * g).toFixed(2)}px` };
});
</script>

<template>
  <span class="mode-bar" :class="`at-${place}`">
    <span v-if="keys.length" class="track" :style="style">
      <span v-for="(k, i) in keys" :key="i" class="mode-seg" :class="{ on: k.mode === current, other: !k.mode }"
        :style="k.mode === current ? { '--mode': thermostatModeColor(domain, k.mode, mode, presets) } : undefined">
        <span class="mdi">{{ icon(k) }}</span><span v-if="words && k.mode" class="word">{{ word(k.mode) }}</span>
      </span>
    </span>
  </span>
</template>

<style scoped>
.mode-bar { display: flex; width: 100%; min-width: 0; justify-content: center; }
/* The place is "at-row", never "row": that is the app's own list row (app.css), which would paint the bar's ground. */
.mode-bar.at-row { justify-content: flex-end; }
.track { display: flex; box-sizing: border-box; min-width: 0; height: 24px; padding: 2px; border-radius: 999px; background: v-bind(TRACK); }
.mode-seg { flex: 1 1 0; min-width: 0; display: flex; align-items: center; justify-content: center; gap: 3px; border-radius: 999px; color: v-bind(SLATE); overflow: hidden; }
.mode-seg .mdi { font-size: var(--icon, 14px); line-height: 1; }
.mode-seg .word { font-size: var(--word, 10px); white-space: nowrap; }
.mode-seg.other { color: v-bind(MUTED); }
.mode-seg.on { background: var(--mode); color: v-bind(ON_ACCENT); }
</style>
