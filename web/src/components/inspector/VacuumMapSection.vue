<script setup lang="ts">
// A floor plan of one's own under a robot vacuum (docs/VACUUM.md, "A map of your own"; the add-on's vacuum_picture.py,
// api/vacuum-map): the robot's map as a picture to draw over, the picture that takes its place on every screen, and
// where it lies. The robot keeps driving on it. It belongs to the robot (and to the map of the floor it is on), not to this
// tile: set here, it is the standard of that robot on every tile of every screen, and the section says so.
import { computed, ref, watch } from "vue";
import { api, getJson, send } from "../../api";
import { askConfirm } from "../../composables/useConfirm";
import { t } from "../../i18n";
import { asFitted, moved, percent, scaled, type Fit } from "../../model/map-picture";
import { useUiStore } from "../../stores/ui";
import type { Tile } from "../../types";
import Icon from "../ui/Icon.vue";
import Section from "../ui/Section.vue";
import UiSlider from "../ui/UiSlider.vue";

type Own = { digest: string; width: number; height: number; fit: Fit };
type View = { robot: string; map: string | null; screens: string[]; own: Own | null; live: boolean; frame: [number, number] };

const props = defineProps<{ tile: Tile }>();
const ui = useUiStore();
const view = ref<View | null>(null), busy = ref(false), missing = ref(false), placing = ref(false);
const fit = ref<Fit>([0, 0, 1, 1]);
const path = computed(() => `vacuum-map/${props.tile.entity}`);
const picture = computed(() => (view.value?.own ? `api/${path.value}/picture?v=${view.value.own.digest}` : ""));
const template = computed(() => `api/${path.value}/template`);
const name = computed(() => `${props.tile.entity.replace("vacuum.", "")}-map.png`);

function take(next: View) { view.value = next; if (next.own) fit.value = [...next.own.fit]; else placing.value = false; }
async function load() {
  view.value = null; missing.value = false; placing.value = false;
  const entity = props.tile.entity;
  try {
    const found = await getJson<View>(path.value);
    if (entity === props.tile.entity) take(found);
  } catch { if (entity === props.tile.entity) missing.value = true; }
}
watch(() => props.tile.entity, load, { immediate: true });

async function run(work: () => Promise<View>) {
  busy.value = true;
  try { take(await work()); return true; } catch (error) { ui.toast((error as Error).message); return false; } finally { busy.value = false; }
}
// Saved the way the editor's other downloads are (FirmwareDownload.vue): fetched, then handed to the browser as a file. A
// plain link with `download` did nothing in Home Assistant's frame (2026-12-15).
const saving = ref(false);
async function save() {
  if (saving.value) return;
  saving.value = true;
  try {
    const url = URL.createObjectURL(await (await api(`${path.value}/template?save=1`)).blob());
    const link = Object.assign(document.createElement("a"), { href: url, download: name.value });
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 60_000);
  } catch (error) { ui.toast((error as Error).message); } finally { saving.value = false; }
}
const input = ref<HTMLInputElement | null>(null), dropping = ref(false);
async function use(file: File | null | undefined) {
  if (!file || !file.type.startsWith("image/")) return;
  const added = await run(async () => (await api(path.value, { method: "POST", body: file, headers: { "Content-Type": file.type } })).json());
  // One with the shape of the download lies right by itself; any other is laid over the walls by hand.
  if (added && view.value?.own && view.value.own.fit.join() !== "0,0,1,1") placing.value = true;
}
function picked(event: Event) { const field = event.target as HTMLInputElement; void use(field.files?.[0]); field.value = ""; }
function dropped(event: DragEvent) { dropping.value = false; void use(event.dataTransfer?.files?.[0]); }
async function forget() {
  if (await askConfirm(t("editor.tile.map_picture.remove_ask"), { confirm: t("editor.common.remove") })) await run(() => send<View>(path.value, "DELETE"));
}
const keep = () => run(() => send<View>(path.value, "PUT", { fit: fit.value }));
function again() { if (view.value?.own) { fit.value = asFitted(view.value.own.width, view.value.own.height); void keep(); } }

// ---- Over the walls: dragged, and scaled around its middle ----
const stage = ref<HTMLElement | null>(null);
let from: { x: number; y: number; fit: Fit } | null = null;
function down(event: PointerEvent) {
  if (!placing.value || busy.value) return;
  from = { x: event.clientX, y: event.clientY, fit: [...fit.value] };
  (event.currentTarget as HTMLElement).setPointerCapture(event.pointerId);
}
function drag(event: PointerEvent) {
  const box = stage.value?.getBoundingClientRect();
  if (from && box) fit.value = moved(from.fit, (event.clientX - from.x) / box.width, (event.clientY - from.y) / box.height);
}
function up() { if (from && from.fit.join() !== fit.value.join()) void keep(); from = null; }
const size = computed(() => (view.value?.own ? percent(fit.value, asFitted(view.value.own.width, view.value.own.height)) : 100));
function scale(value: number) { if (view.value?.own) fit.value = scaled(fit.value, asFitted(view.value.own.width, view.value.own.height), value); }
const laid = computed(() => ({ left: `${fit.value[0] * 100}%`, top: `${fit.value[1] * 100}%`, width: `${fit.value[2] * 100}%`, height: `${fit.value[3] * 100}%` }));
</script>

<template>
  <Section :title="t('editor.tile.map_picture.title')" class="vacuum-map" :hint="t('editor.tile.map_picture.hint')">
    <p v-if="missing" class="hint">{{ t("editor.tile.map_picture.none") }}</p>
    <template v-else>
      <div ref="stage" class="map-stage" :class="{ placing, dropping }" @pointerdown="down" @pointermove="drag" @pointerup="up" @pointercancel="up"
        @dragover.prevent="dropping = true" @dragleave="dropping = false" @drop.prevent="dropped">
        <img v-if="picture" class="own" :src="picture" :style="laid" alt="" draggable="false" />
        <img v-if="view && (!picture || placing)" class="walls" :class="{ over: picture }" :src="template" @error="missing = !picture" :alt="t('editor.tile.map_picture.robots')" draggable="false" />
      </div>
      <p v-if="picture && view" class="map-owner">
        <strong>{{ view.map ? t("editor.tile.map_picture.belongs_map", { robot: view.robot, map: view.map }) : t("editor.tile.map_picture.belongs", { robot: view.robot }) }}</strong>
        <template v-if="view.screens.length">{{ " " + t("editor.tile.map_picture.screens", { screens: view.screens.join(", ") }) }}</template>
      </p>
      <template v-if="placing">
        <p class="hint">{{ t("editor.tile.map_picture.place_hint") }}</p>
        <label class="map-size"><span>{{ t("editor.tile.map_picture.size") }}</span>
          <UiSlider :model-value="size" :min="40" :max="250" :label="t('editor.tile.map_picture.size')" @update:model-value="scale" @commit="keep" /></label>
        <div class="map-keys">
          <button type="button" class="btn quiet" :disabled="busy" @click="again">{{ t("editor.tile.map_picture.again") }}</button>
          <button type="button" class="btn primary" @click="placing = false">{{ t("editor.tile.map_picture.done") }}</button>
        </div>
      </template>
      <template v-else>
        <div class="map-keys">
          <a class="btn quiet" :href="`${template}?save=1`" :download="name" :aria-busy="saving" @click.prevent="save"><Icon name="tray-arrow-down" />{{ t("editor.tile.map_picture.download") }}</a>
          <button type="button" class="btn" :class="picture ? 'quiet' : 'primary'" :disabled="busy || !view" @click="input?.click()">{{ picture ? t("editor.tile.map_picture.another") : t("editor.tile.map_picture.use", { robot: view?.robot ?? "" }) }}</button>
          <button v-if="picture" type="button" class="btn quiet" @click="placing = true">{{ t("editor.tile.map_picture.place") }}</button>
          <button v-if="picture" type="button" class="btn quiet" :disabled="busy" @click="forget">{{ t("editor.tile.map_picture.remove") }}</button>
        </div>
        <details v-if="!picture" class="map-prompt"><summary>{{ t("editor.tile.map_picture.prompt_title") }}</summary>
          <p>{{ t("editor.tile.map_picture.prompt") }}</p>
          <button type="button" class="btn quiet mini" @click="ui.copyText(t('editor.tile.map_picture.prompt'), undefined, 'map_prompt')">{{ t("editor.tile.map_picture.prompt_copy") }}</button>
        </details>
      </template>
      <input ref="input" type="file" accept="image/*" hidden @change="picked" />
    </template>
  </Section>
</template>

<style scoped>
.map-stage { position: relative; aspect-ratio: 3 / 2; overflow: hidden; border-radius: 10px; background: #fff; border: 1px solid var(--line); }
.map-stage.dropping { outline: 2px solid var(--accent); outline-offset: 2px; }
.map-stage.placing { cursor: grab; touch-action: none; }
.map-stage.placing:active { cursor: grabbing; }
.map-stage img { position: absolute; display: block; user-select: none; -webkit-user-drag: none; }
.map-stage .own { max-width: none; }
.map-stage .walls { inset: 0; width: 100%; height: 100%; }
.map-stage .walls.over { opacity: .5; mix-blend-mode: multiply; pointer-events: none; }
.map-owner { margin: 10px 0 0; font-size: .85rem; color: var(--muted); }
.map-owner strong { color: var(--ink); font-weight: 600; }
.map-keys { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 10px; }
.map-size { display: grid; gap: 6px; margin-top: 10px; }
.map-prompt { margin-top: 10px; }
.map-prompt summary { cursor: pointer; }
.map-prompt p { margin: 8px 0; }
</style>
