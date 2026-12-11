<script setup lang="ts">
// A button (docs/BUTTON.md) as the glass draws it (button_view.cpp): the card is its key, a face in the key's colour as
// flat as a card, on a low edge of the same colour made deeper, with the icon, the name and the second line it has on the
// face, in the middle or to the left or the right, its name in the size chosen for it. A coloured key is a pastel of its colour, or the colour itself when it
// is bold. A finger on it pushes the face into the edge. Colours as theme_lit.h paints them (model/button-cap.ts), sizes
// in the board's own pixels. A key with a photo of its own shows it on its face as the screen gets it
// (button_images.for_place: its words' place darkened), on a screen whose board draws pictures; a photo dropped on the
// key from the computer becomes its own.
import { computed, onBeforeUnmount, onMounted, ref } from "vue";
import { glyph } from "../../model/topbar";
import { cardLook } from "../../model/card-layout";
import { uiScale } from "../../model/ui-scale";
import { buttonColor, cap, hex, pureColor } from "../../model/button-cap";
import { buttonImageUrl, cssUrl, useButtonImagesStore } from "../../stores/buttonImages";
import { useDocumentStore } from "../../stores/document";
import { useScreenStore } from "../../stores/screen";
import { setTileOption } from "../../editor/tiles";
import type { TileCardView } from "../../composables/useTileCard";

const props = defineProps<{ card: TileCardView }>();
const card = props.card;
const doc = useDocumentStore();
const scr = useScreenStore();
const photos = useButtonImagesStore();
const options = computed(() => card.tile.options?.button);
const look = computed(() => cardLook(doc.screenShape));
const px = (n: number) => `${(n * card.glassScale).toFixed(2)}px`;
const bold = computed(() => Boolean(options.value?.color && (options.value?.bold || pureColor(options.value.color))));
// The edge's depth: button_view.cpp foot_of, half a millimetre of the glass.
const foot = computed(() => {
  const dpi = Math.round(doc.screenShape.dpi || (doc.screenShape.look === "compact" ? 143 : 170)), mm = (n: number) => Math.floor((dpi * n + 12) / 25);
  return Math.max(uiScale(doc.screenShape).px(2), Math.floor((mm(1) + 1) / 2));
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

// The face in the board's own pixels, measured on the mockup: the size its photo is drawn for.
const root = ref<HTMLElement | null>(null);
const face = ref({ width: 0, height: 0 });
let watcher: ResizeObserver | null = null;
onMounted(() => {
  const measure = () => {
    const el = root.value;
    if (!el) return;
    const scale = card.glassScale || 1;
    face.value = { width: Math.round(el.clientWidth / scale), height: Math.round(el.clientHeight / scale) - foot.value };
  };
  measure();
  watcher = new ResizeObserver(measure);
  if (root.value) watcher.observe(root.value);
});
onBeforeUnmount(() => watcher?.disconnect());
// Rounded to the nearest 8 board pixels while the card is resized, so the add-on draws it once per size step.
const photo = computed(() => {
  const image = options.value?.image;
  if (!image || !scr.pictures || face.value.width <= 0 || face.value.height <= 0) return "";
  const step = (n: number) => Math.max(8, Math.round(n / 8) * 8);
  return buttonImageUrl(image, { width: step(face.value.width), height: step(face.value.height), align: align.value });
});
const ink = computed(() => (photo.value ? "#f2f2f2" : hex(paint.value.ink)));
// Its name's size (button_view.cpp layout): the step chosen for it (the tile name's, the headline, the large value, the
// large title where the board has one), a step down while its line is taller than the face; without a choice the tile
// name's, and the headline on a key two rows tall. A line is LVGL's, about 1.17 of the size in Roboto.
const nameFace = computed(() => {
  const l = look.value, chosen = options.value?.size;
  if (!chosen) return card.shape.rows >= 2 ? { size: l.headline, weight: 500 } : { size: l.label, weight: l.labelWeight };
  const steps = [l.label, l.headline, l.watch, l.largeTitle || l.watch];
  const room = face.value.height - uiScale(doc.screenShape).px(4);
  let i = ["s", "m", "l", "xl"].indexOf(chosen);
  while (i > 0 && face.value.height > 0 && Math.round(steps[i] * 1.17) > room) i--;
  return { size: steps[i], weight: i === 0 ? l.labelWeight : 500 };
});

const style = computed(() => ({
  "--foot": px(foot.value), "--radius": px(look.value.radius), "--pad": px(look.value.pad),
  "--face": hex(paint.value.face), "--down": hex(pressed.value.face), "--base": hex(paint.value.foot),
  "--line": paint.value.rim && !photo.value ? hex(paint.value.line) : "transparent", "--ink": ink.value,
  "--soft": photo.value ? ink.value : hex(paint.value.soft), "--icon": photo.value ? ink.value : hex(paint.value.icon),
  "--name": px(nameFace.value.size), "--name-weight": String(nameFace.value.weight), "--line-size": px(look.value.sublabel),
  "--glyph": px(big.value ? look.value.icon * 1.5 : look.value.icon * 0.6),
  ...(photo.value ? { "--photo": cssUrl(photo.value) } : {}),
}));

// A photo from the computer, dropped on the key: kept by the add-on, and the key's own.
const dropping = ref(false);
const takes = (e: DragEvent) => card.live && !card.preview && scr.pictures && Array.from(e.dataTransfer?.items ?? []).some((item) => item.kind === "file" && item.type.startsWith("image/"));
function over(e: DragEvent) {
  if (!takes(e)) return;
  e.preventDefault();
  e.stopPropagation();
  dropping.value = true;
}
async function drop(e: DragEvent) {
  dropping.value = false;
  const file = Array.from(e.dataTransfer?.files ?? []).find((item) => item.type.startsWith("image/"));
  if (!file || !card.live || card.preview || !scr.pictures) return;
  e.preventDefault();
  e.stopPropagation();
  const id = await photos.add(file);
  if (id) setTileOption(card.tile, "button", { ...(options.value ?? { tap: { local: "home" } }), image: id });
}
</script>

<template>
  <span ref="root" class="bk" :class="[`bk-align-${align}`, { 'bk-beside': beside, 'bk-photo': Boolean(photo), 'bk-dropping': dropping }]" :style="style"
    @dragover="over" @dragleave="dropping = false" @drop="drop">
    <span class="bk-foot"></span>
    <span class="bk-face">
      <span v-if="hasIcon" class="bk-glyph mdi">{{ glyph(card.icon) }}</span>
      <span v-if="name || line" class="bk-words">
        <span v-if="name" class="bk-name">{{ name }}</span>
        <span v-if="line" class="bk-line">{{ line }}</span>
      </span>
    </span>
  </span>
</template>

<style scoped>
.bk { position: absolute; inset: 0; display: block; border-radius: var(--radius); }
.bk-foot, .bk-face { position: absolute; left: 0; right: 0; border-radius: var(--radius); box-sizing: border-box; border: 1px solid var(--line); }
.bk-foot { top: var(--foot); bottom: 0; background: var(--base); }
.bk-face { top: 0; bottom: var(--foot); background: var(--face); color: var(--ink); padding: var(--pad);
  display: flex; flex-direction: column; justify-content: center; align-items: center; text-align: center; gap: 2px; transition: transform 140ms ease-out; }
.bk-photo .bk-face { background: var(--photo) center / cover no-repeat, var(--face); }
.bk-dropping .bk-face { outline: 3px dashed var(--accent, #2196f3); outline-offset: -6px; }
.bk-align-left .bk-face { align-items: flex-start; text-align: left; }
.bk-align-right .bk-face { align-items: flex-end; text-align: right; }
.bk-beside .bk-face { flex-direction: row; align-items: center; gap: calc(var(--pad) * 1.2); }
.bk-beside.bk-align-right .bk-face { flex-direction: row-reverse; justify-content: flex-start; }
.bk-beside.bk-align-left .bk-face { justify-content: flex-start; }
.bk-glyph { color: var(--icon); font-size: var(--glyph); line-height: 1; }
.bk-words { display: flex; flex-direction: column; min-width: 0; max-width: 100%; }
.bk-name { font-size: var(--name); font-weight: var(--name-weight); line-height: 1.2; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.bk-line { font-size: var(--line-size); color: var(--soft); line-height: 1.2; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
/* The push, as on the glass: down at once, up as it lets go. */
:global(.tile.button-tile:active) .bk-face { transform: translateY(var(--foot)); background: var(--down); transition-duration: 60ms; }
:global(.tile.button-tile:active) .bk-photo .bk-face { background: var(--photo) center / cover no-repeat, var(--down); filter: brightness(.9); }
</style>
