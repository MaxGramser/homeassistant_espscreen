<script setup lang="ts">
// A button (docs/BUTTON.md): what a tap and a hold do (a page, the screen's own, or something in Home Assistant, and after
// an action a page to go to), whether a tap asks first, its colour, its second line and where its icon and words stand.
// What is stored is button.validate's (the add-on), made by model/button.ts; a choice that still needs its entity or
// action waits for it before anything is stored.
import { computed, onBeforeUnmount, onMounted, ref } from "vue";
import { PopoverContent, PopoverPortal, PopoverRoot, PopoverTrigger } from "reka-ui";
import { t } from "../../i18n";
import { cleanPress, ENTITY_KINDS, kindOf, PRESS_KINDS, pressOf, withEntity, type PressKind } from "../../model/button";
import { buttonColor, cap, hex, pureColor } from "../../model/button-cap";
import rules from "../../model/page-rules.json";
import type { ButtonOptions, ButtonPress, Tile } from "../../types";
import PropRow from "../ui/PropRow.vue";
import Section from "../ui/Section.vue";
import SwitchRow from "../ui/SwitchRow.vue";
import UiPicker from "../ui/UiPicker.vue";
import UiSegmented from "../ui/UiSegmented.vue";
import UiSelect from "../ui/UiSelect.vue";
import { setTileOption } from "../../editor/tiles";
import { useDocumentStore } from "../../stores/document";
import { useInventoryStore } from "../../stores/inventory";
import { useScreenStore } from "../../stores/screen";
import { buttonImageUrl, useButtonImagesStore } from "../../stores/buttonImages";
import { askConfirm } from "../../composables/useConfirm";

type Which = "tap" | "hold";
const doc = useDocumentStore();
const inv = useInventoryStore();
const scr = useScreenStore();
const photos = useButtonImagesStore();
const props = defineProps<{ tile: Tile }>();
const button = computed<ButtonOptions>(() => props.tile.options?.button ?? { tap: { local: "home" } });
function store(next: ButtonOptions) {
  const clean: ButtonOptions = { tap: cleanPress(next.tap),
    ...(next.hold ? { hold: cleanPress(next.hold) } : {}), ...(next.ask ? { ask: true as const } : {}),
    ...(next.color ? { color: next.color } : {}), ...(next.color && next.bold && !pureColor(next.color) ? { bold: true as const } : {}), ...(next.align ? { align: next.align } : {}),
    ...(next.image ? { image: next.image } : {}) };
  setTileOption(props.tile, "button", clean);
}

// ---- The pages a press goes to: every page of this screen, by its title or its number ----
const pages = computed(() => (doc.document?.pages ?? []).map((page, i) => [page.id,
  page.topbar.title.source === "text" && page.topbar.title.text ? `${i + 1} · ${page.topbar.title.text}` : t("editor.tile.button.page_n", { n: i + 1 })] as [string, string]));
const firstPage = computed(() => doc.document?.homePageId ?? pages.value[0]?.[0] ?? "");

// ---- A press: its choice, its entity, its page, its action ----
const kind = (which: Which) => kindOf(button.value[which]);
// A choice that needs what it has not got yet (an entity, an action) is held here until it has.
const waiting = ref<Partial<Record<Which, PressKind>>>({});
const shownKind = (which: Which) => waiting.value[which] ?? kind(which);
const kindChoices = (which: Which) => [...(which === "hold" ? ["none"] : []), ...PRESS_KINDS]
  .map((k) => [k, t(`editor.tile.button.kinds.${k}`)] as [string, string]);
function pickKind(which: Which, value: string) {
  const k = value as PressKind;
  if (k === "none") {
    waiting.value[which] = undefined;
    const rest: ButtonOptions = { ...button.value };
    delete rest.hold;
    store(rest);
    return;
  }
  const press = pressOf(k, button.value[which], firstPage.value);
  if (!press) { waiting.value[which] = k; return; }
  waiting.value[which] = undefined;
  store({ ...button.value, [which]: press });
}
const entityItems = (which: Which) => {
  const domains = ENTITY_KINDS[shownKind(which)]?.domains ?? [];
  return inv.inventory.entities.filter((e) => domains.includes(e.id.split(".")[0])).map((e) => ({ id: e.id, name: e.name || e.id, hint: e.area }));
};
const entityName = (id?: string) => (id ? inv.inventory.entities.find((e) => e.id === id)?.name || id : t("editor.tile.button.choose_entity"));
function pickEntity(which: Which, entity: string) {
  const k = shownKind(which);
  waiting.value[which] = undefined;
  store({ ...button.value, [which]: withEntity(k, button.value[which], entity) });
}
function setPress(which: Which, change: Partial<ButtonPress>) {
  store({ ...button.value, [which]: { ...(button.value[which] ?? {}), ...change } });
}
// After an action, a page to go to: none, or one of the pages.
const thenChoices = computed(() => [["", t("editor.tile.button.stay")] as [string, string], ...pages.value]);
const actsOnEntity = (which: Which) => Boolean(ENTITY_KINDS[shownKind(which)]);
// A custom action: Home Assistant's domain.action, an entity it acts on (if any) and its data as JSON.
const drafts = ref<Record<string, string>>({});
const dataWrong = ref<Partial<Record<Which, boolean>>>({});
function commitAction(which: Which) {
  const key = `${which}-action`, action = (drafts.value[key] ?? button.value[which]?.action ?? "").trim();
  delete drafts.value[key];
  if (!/^[a-z0-9_]+\.[a-z0-9_]+$/.test(action)) return;
  waiting.value[which] = undefined;
  const was = button.value[which]?.action ? button.value[which]! : {};
  store({ ...button.value, [which]: { ...was, action, local: undefined } });
}
function commitData(which: Which) {
  const key = `${which}-data`, text = drafts.value[key];
  if (text === undefined) return;
  delete drafts.value[key];
  try {
    const data = text.trim() ? JSON.parse(text) : undefined;
    if (data !== undefined && (typeof data !== "object" || Array.isArray(data) || data === null)) throw new Error("not an object");
    dataWrong.value[which] = false;
    setPress(which, { data });
  } catch { dataWrong.value[which] = true; }
}
const dataText = (which: Which) => drafts.value[`${which}-data`] ?? (button.value[which]?.data ? JSON.stringify(button.value[which]!.data, null, 2) : "");
const allEntities = computed(() => inv.inventory.entities.map((e) => ({ id: e.id, name: e.name || e.id, hint: e.area })));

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
</script>

<template>
  <Section :title="t('editor.tile.button.does')">
    <template v-for="which in (['tap', 'hold'] as const)" :key="which">
      <PropRow :label="t(`editor.tile.button.${which}`)" :icon="which === 'tap' ? 'gesture-tap' : 'clock-outline'" :hint="t(`editor.tile.button.${which}_hint`)" stack>
        <UiSelect :class="`button-${which}-kind`" :model-value="shownKind(which)" :options="kindChoices(which)" :aria-label="t(`editor.tile.button.${which}`)"
          @update:model-value="(v) => pickKind(which, String(v))" />
        <template v-if="shownKind(which) !== 'none'" #note>
          <div class="button-press">
            <UiPicker v-if="actsOnEntity(which)" :items="entityItems(which)" :placeholder="t('editor.tile.button.search')" :empty="t('editor.tile.button.no_entities')"
              @pick="(id) => pickEntity(which, id)">
              <template #trigger>
                <button type="button" class="btn button-entity" :class="{ empty: !button[which]?.target || waiting[which] }">
                  {{ waiting[which] ? t("editor.tile.button.choose_entity") : entityName(button[which]?.target) }}</button>
              </template>
            </UiPicker>
            <UiSelect v-if="shownKind(which) === 'page'" :model-value="button[which]?.page ?? firstPage" :options="pages" :aria-label="t('editor.tile.button.page')"
              @update:model-value="(v) => setPress(which, { page: String(v) })" />
            <template v-if="shownKind(which) === 'custom'">
              <input class="button-action" :value="drafts[`${which}-action`] ?? button[which]?.action ?? ''" placeholder="light.turn_on" spellcheck="false"
                :aria-label="t('editor.tile.button.action')" @input="drafts[`${which}-action`] = ($event.target as HTMLInputElement).value"
                @blur="commitAction(which)" @keydown.enter="($event.target as HTMLInputElement).blur()" />
              <template v-if="button[which]?.action && !waiting[which]">
                <UiPicker :items="allEntities" :placeholder="t('editor.tile.button.search')" :empty="t('editor.tile.button.no_entities')"
                  @pick="(id) => setPress(which, { target: id })">
                  <template #trigger>
                    <button type="button" class="btn button-entity" :class="{ empty: !button[which]?.target }">
                      {{ button[which]?.target ? entityName(button[which]?.target) : t("editor.tile.button.no_target") }}</button>
                  </template>
                </UiPicker>
                <button v-if="button[which]?.target" type="button" class="link" @click="setPress(which, { target: undefined })">{{ t("editor.tile.button.clear_target") }}</button>
                <textarea class="button-data" rows="3" spellcheck="false" :value="dataText(which)" :placeholder="t('editor.tile.button.data_placeholder')"
                  :aria-label="t('editor.tile.button.data')" @input="drafts[`${which}-data`] = ($event.target as HTMLTextAreaElement).value" @blur="commitData(which)"></textarea>
                <small v-if="dataWrong[which]" class="help warn">{{ t("editor.tile.button.data_wrong") }}</small>
              </template>
            </template>
            <label v-if="button[which]?.action && !waiting[which]" class="button-then">{{ t("editor.tile.button.then") }}
              <UiSelect :model-value="button[which]?.page ?? ''" :options="thenChoices" :aria-label="t('editor.tile.button.then')"
                @update:model-value="(v) => setPress(which, { page: String(v) || undefined })" />
            </label>
          </div>
        </template>
      </PropRow>
    </template>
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
    <PropRow :label="t('editor.tile.button.color')" icon="palette-outline" :hint="t('editor.tile.button.color_hint')">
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
    <SwitchRow v-if="button.color && !pureColor(button.color)" class="button-bold" :label="t('editor.tile.button.bold')" :description="t('editor.tile.button.bold_hint')"
      :model-value="Boolean(button.bold)" @update:model-value="(on) => store({ ...button, bold: on ? true : undefined })" />
    <PropRow :label="t('editor.tile.button.align')" icon="text-short">
      <UiSegmented class="button-align" :model-value="button.align ?? 'center'" :segments="aligns" :label="t('editor.tile.button.align')" @update:model-value="pickAlign" />
    </PropRow>
  </Section>
</template>

<style scoped>
.button-press { display: grid; gap: 6px; min-width: 0; }
.button-entity { justify-content: flex-start; width: 100%; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.button-entity.empty { color: var(--muted); }
.button-action, .button-line { width: 100%; height: 30px; padding: 4px 8px; font-size: 13px; border-radius: 7px; }
.button-action, .button-data { font-family: ui-monospace, monospace; }
.button-data { width: 100%; padding: 6px 8px; font-size: 12px; border-radius: 7px; resize: vertical; }
.button-then { display: grid; gap: 4px; font-size: 12px; color: var(--muted); }
.button-swatch { width: 26px; height: 26px; border-radius: 50%; border: 1px solid rgba(0, 0, 0, 0.12); padding: 0; }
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
.link { justify-self: start; padding: 0; font-size: 12px; color: var(--accent); text-decoration: underline; }
</style>
