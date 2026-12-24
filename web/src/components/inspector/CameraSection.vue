<script setup lang="ts">
// A camera's controls (docs/CAMERA.md, "Controls"; the app's camera_card.py, api/camera-controls): what the screen offers
// beside the picture of the full view, the directions, the zoom and the camera's switches, each found on the camera's
// device by itself. (Keys on the tile itself follow; the app keeps the `tile` choice already.) Each part can be left out, or another entity named where nothing was found.
import { computed, ref, watch } from "vue";
import { getJson } from "../../api";
import { t } from "../../i18n";
import { setTileOption } from "../../editor/tiles";
import type { CameraControls, Tile } from "../../types";
import Section from "../ui/Section.vue";
import SwitchRow from "../ui/SwitchRow.vue";
import UiSelect from "../ui/UiSelect.vue";

type Offer = { found: Record<string, string>; device: Record<string, [string, string][]>; roles: Record<string, string[]>; names: Record<string, string> };
const props = defineProps<{ tile: Tile }>();
const offer = ref<Offer | null>(null);
async function load() {
  const entity = props.tile.entity;
  offer.value = null;
  try {
    const found = await getJson<Offer>(`camera-controls/${entity}`);
    if (entity === props.tile.entity) offer.value = found;
  } catch { /* the section shows nothing to pick */ }
}
watch(() => props.tile.entity, load, { immediate: true });

const T = (key: string, values: Record<string, unknown> = {}) => t(`editor.tile.camera_controls.${key}`, values);
const stored = computed<CameraControls>(() => (props.tile.options?.camera as CameraControls | undefined) ?? {});
function save(next: CameraControls) {
  const out: CameraControls = {};
  if (next.tile) out.tile = next.tile;
  if (next.panel === false) out.panel = false;
  if (next.hide?.length) out.hide = [...next.hide];
  const pick = Object.fromEntries(Object.entries(next.pick ?? {}).filter(([, value]) => value !== undefined));
  if (Object.keys(pick).length) out.pick = pick;
  setTileOption(props.tile, "camera", Object.keys(out).length ? out : undefined);
}
const panel = computed(() => stored.value.panel !== false);

// One row a role: its slot as found or named here, and off. Directions are four slots, named on the device only.
const ROLE_ORDER = ["move", "home", "zoom", "presets", "mode", "privacy", "tracking", "ir", "light", "sleep", "siren"];
const slotOf = (role: string) => (role === "move" ? "up" : offer.value?.roles[role]?.[0] ?? role);
const entityOf = (role: string) => {
  const slot = slotOf(role), picked = stored.value.pick?.[slot];
  return picked !== undefined ? picked : offer.value?.found[slot] ?? "";
};
const shown = (role: string) => !stored.value.hide?.includes(role) && Boolean(entityOf(role));
const rows = computed(() => ROLE_ORDER.filter((role) => role !== "move" || offer.value?.found.up || offer.value?.found.left)
  .map((role) => {
    const slot = slotOf(role), found = offer.value?.found[slot], device = offer.value?.device[slot] ?? [];
    const choices: [string, string][] = [["", found ? T("auto", { name: offer.value?.names[found] ?? found }) : T("auto_none")],
      ...device.filter(([eid]) => eid !== found)];
    const picked = stored.value.pick?.[slot];
    return { role, slot, choices, value: picked ?? "", hidden: Boolean(stored.value.hide?.includes(role)), pickable: role !== "move" && device.length > (found ? 1 : 0) };
  }).filter((row) => row.pickable || offer.value?.found[row.slot]));
const anything = computed(() => ROLE_ORDER.some(shown));
function setShown(role: string, on: boolean) {
  const hide = new Set(stored.value.hide ?? []);
  if (on) hide.delete(role); else hide.add(role);
  save({ ...stored.value, hide: [...hide] });
}
function pick(slot: string, value: string) {
  const next = { ...(stored.value.pick ?? {}) };
  if (value) next[slot] = value; else delete next[slot];
  save({ ...stored.value, pick: next });
}
</script>

<template>
  <Section :title="T('title')" class="camera-section">
    <p class="cc-note">{{ offer && Object.keys(offer.found).length ? T("found", { device: tile.name || tile.entity }) : T("none") }}</p>
    <SwitchRow :label="T('panel')" :description="T('panel_hint')" icon="dock-left" :model-value="panel"
      @update:model-value="(on: boolean) => save({ ...stored, panel: on ? undefined : false })" />
    <template v-if="panel && offer">
      <div v-for="row in rows" :key="row.role" class="cc-role">
        <SwitchRow :label="T(`roles.${row.role}`)" :model-value="!row.hidden" :disabled="!entityOf(row.role)" @update:model-value="(on: boolean) => setShown(row.role, on)" />
        <UiSelect v-if="row.pickable && !row.hidden" class="cc-pick" :model-value="row.value" :options="row.choices"
          :aria-label="T(`roles.${row.role}`)" @update:model-value="(v: string) => pick(row.slot, v)" />
      </div>
      <p v-if="!anything" class="cc-note">{{ T("off") }}</p>
    </template>
  </Section>
</template>

<style scoped>
.cc-note { margin: 0 0 8px; color: var(--muted); font-size: 12px; line-height: 1.4; }
.cc-role { display: flex; flex-direction: column; gap: 4px; }
.cc-pick { margin: 0 0 6px 28px; }
</style>
