<script setup lang="ts">
// A board step of the kind plug_sensor (docs/BOARD_STEPS.md): a loose sensor from the screen's box into its port. The
// picture shows the port, and the screen is asked until it finds the sensor; one that sits in the port beside it is
// said so, because the screen sees that too.
import { computed, onBeforeUnmount, onMounted, ref } from "vue";
import { useStepAsk } from "../../composables/useStepAsk";
import { t } from "../../i18n";
import type { PlugSensorStep, Screen } from "../../types";
import Icon from "../ui/Icon.vue";
import IndicatorBack from "./IndicatorBack.vue";

const ASK_MS = 2000, SILENT_ASKS = 15;
const props = defineProps<{ step: PlugSensorStep; screen: Screen | null }>();
const emit = defineEmits<{ done: [] }>();
const words = (key: string) => t(`editor.steps.kinds.plug_sensor.${key}`);
const ask = useStepAsk(() => props.step, () => props.screen);
const found = ref(props.step.state === "done"), place = ref<string>(props.step.found), silent = ref(0);
const state = computed(() => (found.value ? "found" : place.value === "other_port" ? "wrong" : "waiting"));
let alive = true;
onBeforeUnmount(() => { alive = false; });
onMounted(async () => {
  while (alive && !found.value) {
    await new Promise((resolve) => setTimeout(resolve, ASK_MS));
    if (!alive) return;
    const now = await ask();
    silent.value = now ? 0 : silent.value + 1;
    if (now) place.value = now.found;
    if (now?.state === "done") {
      found.value = true;
      emit("done");
    }
  }
});
</script>

<template>
  <div class="plug-step" :data-state="state">
    <IndicatorBack :alt="words('picture')" :here="words('here')" :state="state" />
    <p v-if="state === 'found'" class="plug-now good" id="step-done" role="status"><Icon name="check-circle" />{{ words("found") }}</p>
    <p v-else-if="state === 'wrong'" class="ob-note warn" id="step-other-port" role="status"><Icon name="alert-circle-outline" />{{ words("other_port") }}</p>
    <p v-else class="plug-now" id="step-now" role="status"><span class="spin small"></span>{{ words(silent >= SILENT_ASKS ? "silent" : "waiting") }}</p>
  </div>
</template>

<style scoped>
.plug-step { width: 100%; display: flex; flex-direction: column; align-items: center; gap: 18px; margin-top: 26px; }
.plug-now { display: inline-flex; align-items: center; gap: 10px; margin: 0; max-width: 560px; font-size: 16px; line-height: 1.45; color: var(--ink-2); text-align: left; }
.plug-now.good { color: var(--ink); font-weight: 500; }
.plug-now.good .ui-icon { font-size: 22px; color: var(--good); }
.plug-step .ob-note { margin-top: 0; text-align: left; }
</style>
