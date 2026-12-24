<script setup lang="ts">
// A button (docs/BUTTON.md): what a tap and a hold do (a page, the screen's own, or something in Home Assistant, and after
// an action a page to go to), whether a tap asks first, its colour, its second line, where its icon and words stand and
// how large its icon and its name are.
// What is stored is button.validate's (the add-on), made by model/button.ts; a choice that still needs its entity or
// action waits for it before anything is stored.
import { computed, onBeforeUnmount, onMounted, ref, watch } from "vue";
import { PopoverContent, PopoverPortal, PopoverRoot, PopoverTrigger } from "reka-ui";
import { t } from "../../i18n";
import { cleanPress } from "../../model/button";
import { buttonColor, cap, hex, pureColor } from "../../model/button-cap";
import rules from "../../model/page-rules.json";
import type { ButtonOptions, ButtonPress, ButtonSize, ScreenShape, Tile } from "../../types";
import PropRow from "../ui/PropRow.vue";
import Section from "../ui/Section.vue";
import SwitchRow from "../ui/SwitchRow.vue";
import UiSegmented from "../ui/UiSegmented.vue";
import ButtonPressWizard from "./ButtonPressWizard.vue";
import { setTileOption } from "../../editor/tiles";
import { useBuildsStore } from "../../stores/builds";
import { useDocumentStore } from "../../stores/document";
import { useInventoryStore } from "../../stores/inventory";
import { useScreenStore } from "../../stores/screen";
import { useScreenIconsStore } from "../../stores/screenIcons";
import { buttonImageUrl, useButtonImagesStore } from "../../stores/buttonImages";
import { askConfirm } from "../../composables/useConfirm";

type Which = "tap" | "hold";
const doc = useDocumentStore();
const scr = useScreenStore();
const photos = useButtonImagesStore();
const icons = useScreenIconsStore();
const inv = useInventoryStore();
const builds = useBuildsStore();
const props = defineProps<{ tile: Tile }>();
const button = computed<ButtonOptions>(() => props.tile.options?.button ?? { tap: { local: "home" } });
function store(next: ButtonOptions) {
  const clean: ButtonOptions = { tap: cleanPress(next.tap),
    ...(next.hold ? { hold: cleanPress(next.hold) } : {}), ...(next.ask ? { ask: true as const } : {}),
    ...(next.color ? { color: next.color } : {}), ...(next.color && next.bold && !pureColor(next.color) ? { bold: true as const } : {}), ...(next.align ? { align: next.align } : {}),
    ...(next.size ? { size: next.size } : {}), ...(next.icon_size ? { icon_size: next.icon_size } : {}), ...(next.image ? { image: next.image } : {}) };
  setTileOption(props.tile, "button", clean);
}

// ---- The pages a press goes to: every page of this screen, by its title or its number ----
const pages = computed(() => (doc.document?.pages ?? []).map((page, i) => [page.id,
  page.topbar.title.source === "text" && page.topbar.title.text ? `${t("editor.tile.button.page_n", { n: i + 1 })} · ${page.topbar.title.text}` : t("editor.tile.button.page_n", { n: i + 1 })] as [string, string]));

// ---- A press: set by its wizard, one question at a time ----
function setPress(which: Which, press: ButtonPress | undefined) {
  if (which === "tap") { if (press) store({ ...button.value, tap: press }); return; }
  const rest: ButtonOptions = { ...button.value };
  if (press) rest.hold = press; else delete rest.hold;
  store(rest);
}

// ---- Its own photo (docs/BUTTON.md, "A picture"): the ones kept, a new one picked, dropped here or pasted ----
if (!photos.loaded) void photos.load();
const fileInput = ref<HTMLInputElement | null>(null);
const dropping = ref(false);
async function usePhoto(file: Blob | null | undefined) {
  if (!file || !file.type.startsWith("image/")) return;
  const id = await photos.add(file);
  if (id) store({ ...button.value, image: id });
}
function picked(e: Event) {
  const input = e.target as HTMLInputElement;
  void usePhoto(input.files?.[0]);
  input.value = "";
}
function dropped(e: DragEvent) {
  dropping.value = false;
  void usePhoto(Array.from(e.dataTransfer?.files ?? []).find((file) => file.type.startsWith("image/")));
}
// A photo pasted (⌘V) while this button's settings are open, and no text field takes it.
function pasted(e: ClipboardEvent) {
  const target = e.target as HTMLElement | null;
  if (!scr.pictures || target?.closest("input, textarea, [contenteditable]")) return;
  const file = Array.from(e.clipboardData?.files ?? []).find((item) => item.type.startsWith("image/"));
  if (!file) return;
  e.preventDefault();
  void usePhoto(file);
}
onMounted(() => window.addEventListener("paste", pasted));
onBeforeUnmount(() => window.removeEventListener("paste", pasted));
async function forget(id: string) {
  if (!(await askConfirm(t("editor.tile.button.photo_remove_ask"), { confirm: t("editor.common.remove") }))) return;
  if (button.value.image === id) store({ ...button.value, image: undefined });
  await photos.remove(id);
}

// ---- How it looks: its second line, its colour, where its icon and words stand ----
const subText = computed(() => { const sub = String(props.tile.options?.sub ?? ""); return sub.startsWith("text:") ? sub.slice(5) : ""; });
function writeSub(text: string) { setTileOption(props.tile, "sub", text.trim() ? `text:${text}` : undefined, `sub:${props.tile.id}`); }
const colors = rules.buttonColors as string[];
const colorOpen = ref(false);
const swatch = (name?: string) => hex(cap(buttonColor(name), false, true).face);
// White and black have no name among Home Assistant's gauge colours in the editor's words: they have their own.
const named = (name: string) => (pureColor(name) ? t(`editor.tile.button.${name}`) : t(`editor.tile.meter.colors.${name}`));
const colorName = (name?: string) => (name ? named(name) : t("editor.tile.button.neutral"));
function pickColor(name?: string) { colorOpen.value = false; store({ ...button.value, color: name }); }
const aligns = computed(() => [{ value: "left", label: t("editor.tile.button.align_left") }, { value: "center", label: t("editor.tile.button.align_center") },
  { value: "right", label: t("editor.tile.button.align_right") }]);
function pickAlign(value: string) { store({ ...button.value, align: value === "center" ? undefined : value as "left" | "right" }); }
// How large its name is: the text steps this screen's board has (button_view.cpp layout), XL only where it has the large
// title; a key keeps XL on a board without it, which draws it as L.
const hasLargest = computed(() => ((doc.screenShape as ScreenShape).fonts?.large_title ?? 0) > 0);
const sizes = computed(() => [{ value: "auto", label: t("editor.tile.button.size_auto") }, { value: "s", label: t("editor.tile.button.size_s") },
  { value: "m", label: t("editor.tile.button.size_m") }, { value: "l", label: t("editor.tile.button.size_l") },
  ...(hasLargest.value ? [{ value: "xl", label: t("editor.tile.button.size_xl") }] : [])]);
const shownSize = computed(() => (button.value.size === "xl" && !hasLargest.value ? "l" : button.value.size ?? "auto"));
function pickSize(value: string) { store({ ...button.value, size: value === "auto" ? undefined : value as ButtonSize }); }
// How large its icon is: the tile's icon size, or the big icon font's, which a build gives the icons this screen's pages
// show large (docs/ICONS.md). A board with 4 MB of flash has no room for that, so there is nothing to choose.
const iconSizes = computed(() => [{ value: "normal", label: t("editor.tile.button.icon_size_normal") }, { value: "l", label: t("editor.tile.button.icon_size_large") }]);
const offersLargeIcon = computed(() => Boolean((doc.screenShape as ScreenShape).own_icons) && Boolean(props.tile.options?.icon) && props.tile.options?.icon !== "auto");
// Set to large while the screen's firmware lacks this icon at that size: it stands there in its usual size until a build.
const largeWaits = computed(() => offersLargeIcon.value && button.value.icon_size === "l" && Boolean(icons.view?.large)
  && !icons.view!.large!.includes(props.tile.options!.icon!));
const buildOfScreen = computed(() => { const screen = inv.inventory.screens.find((s) => s.id === scr.selected); return screen ? builds.buildOf(screen)?.id : undefined; });
watch(buildOfScreen, () => { void icons.load(); });
function pickIconSize(value: string) { store({ ...button.value, icon_size: value === "l" ? "l" : undefined }); }
</script>

<template>
  <Section :title="t('editor.tile.button.does')">
    <PropRow v-for="which in (['tap', 'hold'] as const)" :key="which" :class="`button-${which}`" :label="t(`editor.tile.button.${which}`)"
      :icon="which === 'tap' ? 'gesture-tap' : 'clock-outline'" :hint="t(`editor.tile.button.${which}_hint`)" stack>
      <ButtonPressWizard :model-value="button[which]" :which="which" :pages="pages" @update:model-value="(press) => setPress(which, press)" />
    </PropRow>
    <SwitchRow class="button-ask" :label="t('editor.tile.button.ask')" :description="t('editor.tile.button.ask_hint')" :model-value="Boolean(button.ask)"
      @update:model-value="(on) => store({ ...button, ask: on ? true : undefined })" />
  </Section>

  <Section :title="t('editor.tile.sections.look')">
    <PropRow :label="t('editor.tile.button.photo')" icon="palette-outline" :hint="t(scr.pictures ? 'editor.tile.button.photo_hint' : 'editor.tile.button.photo_none_here')" stack>
      <div v-if="scr.pictures" class="button-photos" :class="{ dropping }" @dragover.prevent="dropping = true" @dragleave="dropping = false" @drop.prevent="dropped">
        <button type="button" class="photo none" :aria-pressed="!button.image ? 'true' : 'false'" :title="t('editor.tile.button.photo_off')" @click="store({ ...button, image: undefined })">
          <span>{{ t("editor.tile.button.photo_off") }}</span></button>
        <span v-for="image in photos.images" :key="image.id" class="photo-item">
          <button type="button" class="photo" :aria-pressed="button.image === image.id ? 'true' : 'false'" :aria-label="t('editor.tile.button.photo_use')"
            :style="{ backgroundImage: `url(${buttonImageUrl(image.id, { width: 160, height: 100 })})` }" @click="store({ ...button, image: image.id })"></button>
          <button type="button" class="forget" :title="t('editor.tile.button.photo_remove')" :aria-label="t('editor.tile.button.photo_remove')" @click="forget(image.id)">✕</button>
        </span>
        <button type="button" class="photo add" :disabled="photos.busy" @click="fileInput?.click()">
          <span>{{ photos.busy ? t("editor.tile.button.photo_adding") : t("editor.tile.button.photo_add") }}</span></button>
        <input ref="fileInput" type="file" accept="image/*" hidden @change="picked" />
      </div>
    </PropRow>
    <PropRow :label="t('editor.tile.button.line')" icon="text-short" :hint="t('editor.tile.button.line_hint')">
      <input class="button-line" :value="subText" maxlength="60" :placeholder="t('editor.tile.sub.text_placeholder')" :aria-label="t('editor.tile.button.line')"
        @focus="doc.beginFieldEdit(`sub:${tile.id}`)" @blur="doc.endFieldEdit()" @input="writeSub(($event.target as HTMLInputElement).value)" />
    </PropRow>
    <PropRow v-if="!scr.paper" :label="t('editor.tile.button.color')" icon="palette-outline" :hint="t('editor.tile.button.color_hint')">
      <PopoverRoot :open="colorOpen" @update:open="(on) => (colorOpen = on)">
        <PopoverTrigger as-child>
          <button type="button" class="button-swatch" :style="{ background: swatch(button.color) }" :title="colorName(button.color)" :aria-label="colorName(button.color)"></button>
        </PopoverTrigger>
        <PopoverPortal>
          <PopoverContent class="ui-popover meter-palette" align="start" :side-offset="6" :collision-padding="10">
            <div class="sw">
              <button type="button" :aria-pressed="!button.color ? 'true' : 'false'" :title="colorName()" :aria-label="colorName()" @click="pickColor()"><i :style="{ background: swatch() }"></i></button>
              <button v-for="choice in colors" :key="choice" type="button" :aria-pressed="button.color === choice ? 'true' : 'false'" :title="colorName(choice)"
                :aria-label="colorName(choice)" @click="pickColor(choice)"><i :style="{ background: swatch(choice) }"></i></button>
            </div>
          </PopoverContent>
        </PopoverPortal>
      </PopoverRoot>
    </PropRow>
    <SwitchRow v-if="!scr.paper && button.color && !pureColor(button.color)" class="button-bold" :label="t('editor.tile.button.bold')" :description="t('editor.tile.button.bold_hint')"
      :model-value="Boolean(button.bold)" @update:model-value="(on) => store({ ...button, bold: on ? true : undefined })" />
    <PropRow :label="t('editor.tile.button.align')" icon="text-short">
      <UiSegmented class="button-align" :model-value="button.align ?? 'center'" :segments="aligns" :label="t('editor.tile.button.align')" @update:model-value="pickAlign" />
    </PropRow>
    <PropRow v-if="offersLargeIcon" :label="t('editor.tile.button.icon_size')" icon="resize" :hint="t(largeWaits ? 'editor.tile.button.icon_size_waits' : 'editor.tile.button.icon_size_hint')">
      <UiSegmented class="button-icon-size" :model-value="button.icon_size ?? 'normal'" :segments="iconSizes" :label="t('editor.tile.button.icon_size')" @update:model-value="pickIconSize" />
    </PropRow>
    <PropRow :label="t('editor.tile.button.size')" icon="format-title" :hint="t('editor.tile.button.size_hint')">
      <UiSegmented class="button-size" :model-value="shownSize" :segments="sizes" :label="t('editor.tile.button.size')" @update:model-value="pickSize" />
    </PropRow>
  </Section>
</template>

<style scoped>
.button-line { width: 100%; height: 30px; padding: 4px 8px; font-size: 13px; border-radius: 7px; }
.button-swatch { flex: 0 0 26px; justify-self: start; width: 26px; min-width: 26px; max-width: 26px; height: 26px; border-radius: 50%; border: 1px solid rgba(0, 0, 0, 0.12); padding: 0; }
.button-photos { display: grid; grid-template-columns: repeat(3, 1fr); gap: 6px; border-radius: 9px; padding: 2px; }
.button-photos.dropping { outline: 2px dashed var(--accent); outline-offset: 2px; }
.photo-item { position: relative; display: block; }
.photo { display: grid; place-items: center; width: 100%; aspect-ratio: 16 / 10; border-radius: 8px; border: 1px solid rgba(0, 0, 0, 0.12);
  background: var(--surface-2, #f2f3f5) center / cover no-repeat; padding: 0; font-size: 11px; color: var(--muted); cursor: pointer; }
.photo[aria-pressed="true"] { outline: 2px solid var(--accent); outline-offset: 1px; }
.photo.add { border-style: dashed; }
.forget { position: absolute; top: 3px; right: 3px; width: 18px; height: 18px; border-radius: 50%; border: 0; padding: 0; font-size: 10px; line-height: 18px;
  background: rgba(0, 0, 0, 0.55); color: #fff; opacity: 0; transition: opacity 120ms; }
.photo-item:hover .forget, .forget:focus-visible { opacity: 1; }
</style>
