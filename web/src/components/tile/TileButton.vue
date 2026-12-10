<script setup lang="ts">
// A button (docs/BUTTON.md) as the glass draws it (runtime_tiles render_slot, tile_widgets_lvgl.h cap_draw): the card is
// its key, a face in the key's colour over a foot of the same colour made deeper, with the icon, the name and the second
// line it has on the face, in the middle or to the left or the right. A coloured key is a pastel of its colour, or the
// colour itself when it is bold. A finger on it pushes the face into the foot.
// Colours as theme_lit.h paints them (model/button-cap.ts), sizes in the board's own pixels.
import { computed } from "vue";
import { glyph } from "../../model/topbar";
import { cardLook } from "../../model/card-layout";
import { uiScale } from "../../model/ui-scale";
import { buttonColor, cap, hex, pureColor } from "../../model/button-cap";
import { useDocumentStore } from "../../stores/document";
import type { TileCardView } from "../../composables/useTileCard";

const props = defineProps<{ card: TileCardView }>();
const card = props.card;
const doc = useDocumentStore();
const options = computed(() => card.tile.options?.button);
const look = computed(() => cardLook(doc.screenShape));
const px = (n: number) => `${(n * card.glassScale).toFixed(2)}px`;
// The foot's depth: tile_widgets_lvgl.h cap_foot, a millimetre and a half of the glass on a bold key, one on any other.
const bold = computed(() => Boolean(options.value?.color && (options.value?.bold || pureColor(options.value.color))));
const foot = computed(() => {
  const dpi = Math.round(doc.screenShape.dpi || (doc.screenShape.look === "compact" ? 143 : 170)), mm = (n: number) => Math.floor((dpi * n + 12) / 25);
  const px = uiScale(doc.screenShape).px;
  return bold.value ? Math.max(px(5), Math.floor((mm(3) + 1) / 2)) : Math.max(px(4), mm(1));
});
const paint = computed(() => cap(buttonColor(options.value?.color), false, bold.value));
const pressed = computed(() => cap(buttonColor(options.value?.color), true, bold.value));
const name = computed(() => card.tile.name);
const line = computed(() => { const sub = String(card.tile.options?.sub ?? ""); return sub.startsWith("text:") ? sub.slice(5) : ""; });
const hasIcon = computed(() => Boolean(card.tile.options?.icon && card.tile.options.icon !== "auto"));
const align = computed(() => options.value?.align ?? "center");
// Its icon beside its words on a key twice as wide as it is tall that is set to a side; above them on any other.
const beside = computed(() => align.value !== "center" && hasIcon.value && Boolean(name.value || line.value) && card.shape.columns >= 2 * card.shape.rows);
const big = computed(() => card.shape.rows >= 2 || (!name.value && !line.value));
const style = computed(() => ({
  "--foot": px(foot.value), "--radius": px(look.value.radius), "--pad": px(look.value.pad),
  "--top": hex(paint.value.top), "--face": hex(paint.value.face), "--down": hex(pressed.value.face), "--base": hex(paint.value.foot),
  "--line": paint.value.rim ? hex(paint.value.line) : "transparent", "--ink": hex(paint.value.ink), "--soft": hex(paint.value.soft), "--icon": hex(paint.value.icon),
  "--name": px(card.shape.rows >= 2 ? look.value.headline : look.value.label), "--line-size": px(look.value.sublabel),
  "--glyph": px(big.value ? look.value.icon * 1.5 : look.value.icon * 0.6),
}));
</script>

<template>
  <span class="key" :class="[`align-${align}`, { beside }]" :style="style">
    <span class="foot"></span>
    <span class="face">
      <span v-if="hasIcon" class="glyph mdi">{{ glyph(card.icon) }}</span>
      <span v-if="name || line" class="words">
        <span v-if="name" class="name">{{ name }}</span>
        <span v-if="line" class="line">{{ line }}</span>
      </span>
    </span>
  </span>
</template>

<style scoped>
.key { position: absolute; inset: 0; display: block; border-radius: var(--radius); }
.foot, .face { position: absolute; left: 0; right: 0; border-radius: var(--radius); box-sizing: border-box; border: 1px solid var(--line); }
.foot { top: var(--foot); bottom: 0; background: var(--base); box-shadow: 0 3px 10px -2px rgb(0 0 0 / .28); transition: box-shadow 140ms ease-out; }
.face { top: 0; bottom: var(--foot); background: linear-gradient(var(--top), var(--face)); color: var(--ink); padding: var(--pad);
  display: flex; flex-direction: column; justify-content: center; align-items: center; text-align: center; gap: 2px; transition: transform 140ms ease-out; }
.align-left .face { align-items: flex-start; text-align: left; }
.align-right .face { align-items: flex-end; text-align: right; }
.beside .face { flex-direction: row; align-items: center; gap: calc(var(--pad) * 1.2); }
.beside.align-right .face { flex-direction: row-reverse; justify-content: flex-start; }
.beside.align-left .face { justify-content: flex-start; }
.glyph { color: var(--icon); font-size: var(--glyph); line-height: 1; }
.words { display: flex; flex-direction: column; min-width: 0; max-width: 100%; }
.name { font-size: var(--name); font-weight: 700; line-height: 1.2; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.line { font-size: var(--line-size); color: var(--soft); line-height: 1.2; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
/* The push, as on the glass: down at once, up as it lets go. */
:global(.tile.button-tile:active) .face { transform: translateY(var(--foot)); background: var(--down); transition-duration: 60ms; }
:global(.tile.button-tile:active) .foot { box-shadow: none; transition-duration: 60ms; }
</style>
