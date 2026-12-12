<script setup lang="ts">
// How a cover is drawn (docs/COVERS.md): what hangs there, the side it closes from, its style and the colour of its
// cloth. Everything is right by itself where Home Assistant knows what the cover is, and the first choice of each says
// what that comes to here. A choice under the pointer shows on the tile before it is picked.
import { computed } from "vue";
import { t } from "../../i18n";
import { COVER, coverCloses, coverKind, coverLook, coverSides, usualLook } from "../../model/cover-look";
import { offeredChoices } from "../../model/tile-options";
import { setTileOption, setTileOptions } from "../../editor/tiles";
import { useDocumentStore } from "../../stores/document";
import { useEntitiesStore } from "../../stores/entities";
import { useInspectorStore } from "../../stores/inspector";
import { useInventoryStore } from "../../stores/inventory";
import { useScreenStore } from "../../stores/screen";
import type { Tile } from "../../types";
import ChoiceField from "../ChoiceField.vue";
import PropRow from "../ui/PropRow.vue";
import Section from "../ui/Section.vue";

const props = defineProps<{ tile: Tile }>();
const doc = useDocumentStore(), entities = useEntitiesStore(), insp = useInspectorStore(), inv = useInventoryStore(), scr = useScreenStore();

const options = computed(() => props.tile.options ?? {});
const deviceClass = computed(() => entities.liveOf(props.tile.entity)?.a?.device_class);
const windows = computed(() => Boolean(scr.currentScreen?.cover_window));
const offer = (key: string, choices: [string, string][], now: string) => offeredChoices(props.tile, key, choices, now, true);
const byItself = (what: string) => t("editor.tile.cover.auto", { what });

// ---- What it is ----
const kindName = (kind: string) => t(`editor.tile.cover.kinds.${kind}`);
const kind = computed(() => options.value.cover_kind ?? "auto");
const kinds = computed(() => offer("cover_kind", COVER.cover_kind.map((key) => [key, key === "auto" ? byItself(kindName(coverKind(undefined, deviceClass.value))) : kindName(key)] as [string, string]), kind.value));
// An edge the new kind does not have goes with the old one.
function pickKind(value: string) {
  const sides = coverSides(coverKind({ cover_kind: value }, deviceClass.value)), closes = options.value.closes;
  if (closes && !sides.includes(closes)) setTileOptions(props.tile, { cover_kind: value, closes: "auto" });
  else setTileOption(props.tile, "cover_kind", value);
}

// ---- Where it closes from ----
const drawnKind = computed(() => coverKind(options.value, deviceClass.value));
const sides = computed(() => coverSides(drawnKind.value));
const sideName = (side: string) => t(`editor.tile.cover.sides.${side}`);
const closes = computed(() => (options.value.closes && sides.value.includes(options.value.closes) ? options.value.closes : "auto"));
const closings = computed(() => offer("closes", [["auto", byItself(sideName(coverCloses({ cover_kind: options.value.cover_kind }, deviceClass.value)))],
  ...sides.value.map((side) => [side, sideName(side)] as [string, string])], closes.value));

// ---- How it looks ----
const look = computed(() => options.value.cover_look ?? "auto");
const lookName = (key: string) => t(`editor.tile.cover.looks.${key}`);
const looks = computed(() => offer("cover_look", COVER.cover_look.map((key) => [key, key === "auto" ? byItself(lookName(usualLook(windows.value, doc.screenShape))) : lookName(key)] as [string, string]), look.value));
const drawnLook = computed(() => coverLook(options.value, windows.value, doc.screenShape));

// ---- Its cloth, in the colours every tile has ----
const fabric = computed(() => options.value.fabric ?? "auto");
const fabrics = computed(() => COVER.fabric.map((key) => ({ key, name: key === "auto" ? t("editor.tile.cover.fabric_auto") : inv.inventory.backgrounds?.[key]?.label || key })));
const fabricName = computed(() => fabrics.value.find((item) => item.key === fabric.value)?.name ?? "");
function preview(key: string | null) {
  if (key && props.tile.id && key !== fabric.value) insp.optionPreview = { tileId: props.tile.id, key: "fabric", value: key };
  else if (insp.optionPreview?.key === "fabric") insp.optionPreview = null;
}
</script>

<template>
  <Section :title="t('editor.tile.cover.title')" class="cover-section">
    <PropRow :label="t('editor.tile.cover.kind')" icon="label-outline" :hint="t(deviceClass ? 'editor.tile.cover.kind_hint' : 'editor.tile.cover.kind_unknown')">
      <ChoiceField :choices="kinds" :value="kind" :tile="tile" preview-key="cover_kind" :aria-label="t('editor.tile.cover.kind')" @pick="pickKind" />
    </PropRow>
    <PropRow v-if="sides.length > 1" :label="t('editor.tile.cover.closes')" icon="swap-horizontal">
      <ChoiceField :choices="closings" :value="closes" :tile="tile" preview-key="closes" :aria-label="t('editor.tile.cover.closes')" @pick="(v) => setTileOption(tile, 'closes', v)" />
    </PropRow>
    <PropRow v-if="windows" :label="t('editor.tile.cover.look')" icon="eye-outline" :hint="t(`editor.tile.cover.look_hints.${drawnLook}`)">
      <ChoiceField :choices="looks" :value="look" :tile="tile" preview-key="cover_look" :aria-label="t('editor.tile.cover.look')" @pick="(v) => setTileOption(tile, 'cover_look', v)" />
    </PropRow>
    <PropRow v-if="windows && drawnLook !== 'flat'" :label="t('editor.tile.cover.fabric')" icon="palette-outline" stack>
      <template #aside>{{ fabricName }}</template>
      <div class="sw fabrics" @pointerleave="preview(null)">
        <button v-for="item in fabrics" :key="item.key" type="button" :aria-label="t('editor.tile.cover.fabric_aria', { name: item.name })" :title="item.name"
          :aria-pressed="fabric === item.key ? 'true' : 'false'" @pointerenter="preview(item.key)" @click="preview(null); setTileOption(tile, 'fabric', item.key)">
          <i :class="item.key"></i>
        </button>
      </div>
    </PropRow>
  </Section>
</template>

<style scoped>
/* The cloths as the screen dyes them (theme::fabric): the palette's full colours, a little quieter. */
.fabrics i.red { background: #cc463e; } .fabrics i.orange { background: #de7f26; } .fabrics i.yellow { background: #e4ba40; }
.fabrics i.green { background: #489754; } .fabrics i.mint { background: #26897d; } .fabrics i.blue { background: #3080c9; }
.fabrics i.purple { background: #906fbd; } .fabrics i.pink { background: #c74e7f; } .fabrics i.gray { background: #6f747a; }
</style>
