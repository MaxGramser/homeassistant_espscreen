<script setup lang="ts">
// How a cover is drawn (docs/COVERS.md): what hangs there, the side it closes from, its style and the colour of its
// cloth. Everything is right by itself where Home Assistant knows what the cover is, and the first choice of each says
// what that comes to here. A choice under the pointer shows on the tile before it is picked.
import { computed } from "vue";
import { t } from "../../i18n";
import { COVER, coverCloses, coverDrawn, coverKind, coverLook, coverSides, usualLook } from "../../model/cover-look";
import { offeredChoices } from "../../model/tile-options";
import { setTileOption, setTileOptions, withOption } from "../../editor/tiles";
import { useTilePreview } from "../../composables/useTilePreview";
import { useEntitiesStore } from "../../stores/entities";
import { useInventoryStore } from "../../stores/inventory";
import { useScreenStore } from "../../stores/screen";
import type { Tile } from "../../types";
import ChoiceField from "../ChoiceField.vue";
import PropRow from "../ui/PropRow.vue";
import Section from "../ui/Section.vue";

const props = defineProps<{ tile: Tile }>();
const entities = useEntitiesStore(), inv = useInventoryStore(), scr = useScreenStore();

const options = computed(() => props.tile.options ?? {});
const deviceClass = computed(() => entities.liveOf(props.tile.entity)?.a?.device_class);
// A blind that only turns its slats is drawn as them, whatever it is called and wherever it closes from; a cover with
// neither a position nor its slats' angle is keys alone, and nothing here changes it.
const drawn = computed(() => coverDrawn(entities.liveOf(props.tile.entity)?.a));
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
const looks = computed(() => offer("cover_look", COVER.cover_look.map((key) => [key, key === "auto" ? byItself(lookName(usualLook(windows.value))) : lookName(key)] as [string, string]), look.value));
const drawnLook = computed(() => coverLook(options.value, windows.value));

// ---- Its cloth, in the colours every tile has ----
const fabric = computed(() => options.value.fabric ?? "auto");
const fabrics = computed(() => COVER.fabric.map((key) => ({ key, name: key === "auto" ? t("editor.tile.cover.fabric_auto") : inv.inventory.backgrounds?.[key]?.label || key })));
const fabricName = computed(() => fabrics.value.find((item) => item.key === fabric.value)?.name ?? "");
const cloth = useTilePreview(() => props.tile);
const preview = (key: string | null) => cloth.show(key && key !== fabric.value ? withOption(props.tile, "fabric", key) : null);
cloth.offer(() => (windows.value && drawnLook.value !== "flat" ? fabrics.value.map((item) => withOption(props.tile, "fabric", item.key)) : []));
</script>

<template>
  <Section v-if="drawn" :title="t('editor.tile.cover.title')" class="cover-section">
    <PropRow v-if="drawn === 'cover'" :label="t('editor.tile.cover.kind')" icon="label-outline" :hint="t(deviceClass ? 'editor.tile.cover.kind_hint' : 'editor.tile.cover.kind_unknown')">
      <ChoiceField :choices="kinds" :value="kind" :tile="tile" preview-key="cover_kind" :aria-label="t('editor.tile.cover.kind')" @pick="pickKind" />
    </PropRow>
    <PropRow v-if="drawn === 'cover' && sides.length > 1" :label="t('editor.tile.cover.closes')" icon="swap-horizontal">
      <ChoiceField :choices="closings" :value="closes" :tile="tile" preview-key="closes" :aria-label="t('editor.tile.cover.closes')" @pick="(v) => setTileOption(tile, 'closes', v)" />
    </PropRow>
    <PropRow v-if="windows && !scr.paper" :label="t('editor.tile.cover.look')" icon="eye-outline" :hint="t(`editor.tile.cover.look_hints.${drawnLook}`)">
      <ChoiceField :choices="looks" :value="look" :tile="tile" preview-key="cover_look" :aria-label="t('editor.tile.cover.look')" @pick="(v) => setTileOption(tile, 'cover_look', v)" />
    </PropRow>
    <PropRow v-if="windows && !scr.paper && drawnLook !== 'flat'" :label="t('editor.tile.cover.fabric')" icon="palette-outline" stack>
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
