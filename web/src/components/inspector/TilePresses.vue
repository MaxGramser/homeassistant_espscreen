<script setup lang="ts">
// What a tap and a hold do on a tile that is no button (docs/BUTTON.md, "On any other tile"). The tile's own choices come
// first, as they always were; the last one, Something else, opens the wizard a button has, for a page, a scene, a device
// or anything of the screen's own. Nothing is stored before the wizard has an answer, and going back to one of the tile's
// own choices takes the press away. The keys and sliders on the tile are not its tap: they keep working either way.
import { computed, ref, watch } from "vue";
import { t } from "../../i18n";
import { ownKinds } from "../../model/button";
import type { ButtonPress, Tile } from "../../types";
import ChoiceField from "../ChoiceField.vue";
import PropRow from "../ui/PropRow.vue";
import SwitchRow from "../ui/SwitchRow.vue";
import ButtonPressWizard from "./ButtonPressWizard.vue";
import { usePresses, type Which } from "../../composables/usePresses";
import { useEntitiesStore } from "../../stores/entities";
import { useScreenStore } from "../../stores/screen";

// `taps` and `tap`: the tile's own choices for a tap and the one it has now; none where a tap does one thing.
const props = defineProps<{ tile: Tile; taps?: [string, string][]; tap?: string }>();
const emit = defineEmits<{ pick: [value: string] }>();
const scr = useScreenStore();
const entities = useEntitiesStore();
const { pages, store, setPress } = usePresses(() => props.tile);

const presses = computed(() => props.tile.options?.button);
// Something else is chosen and its question still open: the tile keeps what it had until there is an answer.
const asking = ref<Which | null>(null);
watch(() => props.tile.id, () => { asking.value = null; });
const custom = (which: Which) => asking.value === which || Boolean(presses.value?.[which]) && !(which === "tap" && props.tap === "action");
const more: [string, string] = ["custom", t("editor.tile.press.custom")];
const tapChoices = computed(() => [...(props.taps ?? [["auto", t("editor.tile.tap.auto")] as [string, string]]), more]);
const holdChoices = computed(() => [["auto", t("editor.tile.tap.auto")] as [string, string], more]);
const tapValue = computed(() => (custom("tap") ? "custom" : props.tap ?? "auto"));
const holdValue = computed(() => (custom("hold") ? "custom" : "auto"));
const kinds = computed(() => ownKinds(props.tile.entity, entities.capabilities[props.tile.entity]?.toggle));

function pick(which: Which, value: string) {
  if (value === "custom") { if (!presses.value?.[which]) asking.value = which; return; }
  asking.value = null;
  if (which === "tap" && props.taps) emit("pick", value);
  else if (presses.value?.[which]) setPress(which, undefined);
}
function set(which: Which, press: ButtonPress | undefined) { asking.value = null; setPress(which, press); }
// The wizard closed without an answer: the tile's own choice stands again.
function closed(which: Which) { if (asking.value === which) asking.value = null; }
const asksFirst = computed(() => custom("tap") && Boolean(presses.value?.tap) && presses.value?.tap?.local !== "none");
const old = computed(() => scr.currentScreen?.tile_press === false && Boolean(presses.value || asking.value));
</script>

<template>
  <PropRow class="tile-tap" :label="t('editor.tile.tap.label')" icon="gesture-tap">
    <ChoiceField :choices="tapChoices" :value="tapValue" :aria-label="t('editor.tile.tap.label')" @pick="(v) => pick('tap', v)" />
    <template v-if="$slots.note && tapValue !== 'custom'" #note><slot name="note" /></template>
  </PropRow>
  <slot v-if="tapValue !== 'custom'" />
  <ButtonPressWizard v-if="tapValue === 'custom'" class="tile-tap-press" :key="`tap-${tile.id}`" :model-value="presses?.tap" which="tap" :pages="pages" :own="kinds" :asking="asking === 'tap'"
    @update:model-value="(press) => set('tap', press)" @close="closed('tap')" />
  <SwitchRow v-if="asksFirst" class="tile-ask" :label="t('editor.tile.button.ask')" :description="t('editor.tile.button.ask_hint')" :model-value="Boolean(presses?.ask)"
    @update:model-value="(on) => store({ ...presses, ask: on ? true : undefined })" />
  <PropRow class="tile-hold" :label="t('editor.tile.press.hold')" icon="clock-outline">
    <ChoiceField :choices="holdChoices" :value="holdValue" :aria-label="t('editor.tile.press.hold')" @pick="(v) => pick('hold', v)" />
  </PropRow>
  <ButtonPressWizard v-if="holdValue === 'custom'" class="tile-hold-press" :key="`hold-${tile.id}`" :model-value="presses?.hold" which="hold" :pages="pages" :own="kinds" :asking="asking === 'hold'"
    @update:model-value="(press) => set('hold', press)" @close="closed('hold')" />
  <p v-if="old" class="help warn tile-press-old">{{ t("editor.tile.press.needs_firmware") }}</p>
  <p v-else-if="presses || asking" class="help tile-press-parts">{{ t("editor.tile.press.parts") }}</p>
</template>
