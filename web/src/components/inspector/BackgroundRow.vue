<script setup lang="ts">
// The colour of a tile's card, one row for every tile that has a card: Tessera's own (TileInspector.vue) and a plugin's
// (PluginTileInspector.vue), whose card the core paints as any other unless the plugin gives it a colour that says
// something (ui::set_card_color). What the pointer rests on is drawn on the tile before it is picked.
import { computed } from "vue";
import { t } from "../../i18n";
import { useTilePreview } from "../../composables/useTilePreview";
import { setTileOption, withOption } from "../../editor/tiles";
import { useInventoryStore } from "../../stores/inventory";
import { useScreenStore } from "../../stores/screen";
import type { Tile } from "../../types";
import PropRow from "../ui/PropRow.vue";

const props = defineProps<{ tile: Tile }>();
const scr = useScreenStore();
const inv = useInventoryStore();
const chosen = computed(() => { const own = props.tile.options?.background || "auto"; return scr.backgrounds.some(([key]) => key === own) ? own : "auto"; });
const name = computed(() => inv.inventory.backgrounds?.[chosen.value]?.label || "");
const look = useTilePreview(() => props.tile);
const show = (key: string | null) => look.show(key && key !== chosen.value ? withOption(props.tile, "background", key) : null);
look.offer(() => scr.backgrounds.map(([key]) => withOption(props.tile, "background", key)));
</script>

<template>
  <PropRow :label="t('editor.tile.background.label')" icon="palette-outline" stack>
    <template #aside>{{ name }}</template>
    <div class="sw" @pointerleave="show(null)">
      <button v-for="[option, choice] in scr.backgrounds" :key="option" type="button" :aria-label="t('editor.tile.background.aria', { name: choice.label })" :title="choice.label"
        :aria-pressed="chosen === option ? 'true' : 'false'" @pointerenter="show(option)" @click="show(null); setTileOption(tile, 'background', option)">
        <i :class="choice.color ? '' : option === 'none' ? 'none' : 'auto'" :style="choice.color ? { background: choice.color } : undefined"></i>
      </button>
    </div>
  </PropRow>
</template>
