<script setup lang="ts">
// New screen after its last step (app 0.4.103): the whole way until the screen works, not until its firmware is built.
// Four steps a person knows (model/install-progress.ts journey): the software is made, it goes onto the screen (by the
// add-on, this browser, or the person with a file), the screen starts and joins the Wi-Fi, and Tessera adds it to
// Home Assistant's ESPHome integration and allows its actions (ha_pairing.py). Each says what happens and whether
// anything is asked of the person; ESPHome's own log is a click away. Only when Home Assistant has the screen, online
// and allowed to act, does the page say it is ready, with the way on to its pages. When it stops short, it says where
// and what helps: the build's reason, the hotspot when the Wi-Fi is wrong, the way by hand when Home Assistant asks.
// A board with steps of its own (docs/BOARD_STEPS.md: a second chip that takes a firmware of its own) gets each of them
// as a page before the last one, once the screen works: the same page the card above a screen opens later. Later goes
// on and is kept by the add-on, so the card does not ask again.
import { computed, onBeforeUnmount, ref, watch } from "vue";
import { send } from "../../api";
import { stepsToDo } from "../../model/board-steps";
import { useInventoryStore } from "../../stores/inventory";
import BoardStepView from "../steps/BoardStepView.vue";
import FirmwareDownload from "../FirmwareDownload.vue";
import { KINDS as STEP_KINDS } from "../steps/kinds";
import { ESPHOME_WEB } from "../../model/firmware-job";
import { injectInstaller } from "../../composables/useInstaller";
import { useStepAsk } from "../../composables/useStepAsk";
import { useStickToBottom } from "../../composables/useStickToBottom";
import { t } from "../../i18n";
import { useScreenStore } from "../../stores/screen";
import { useSessionStore } from "../../stores/session";
import { useUiStore } from "../../stores/ui";
import BrowserFlash from "../BrowserFlash.vue";
import DeviceArt from "../DeviceArt.vue";
import FillTile from "./FillTile.vue";
import Icon from "../ui/Icon.vue";

const ui = useUiStore(), session = useSessionStore(), scr = useScreenStore();
const install = injectInstaller();
const keyBox = ref<HTMLElement | null>(null);
const logBox = ref<HTMLElement | null>(null);
useStickToBottom(logBox, () => install.logs.length, { near: 40 });

const name = computed(() => install.installer.friendly);
// The firmware GitHub made ahead goes on (docs/PREBUILT.md): it is fetched, not built.
const quick = computed(() => !!install.job?.prebuilt);
const saved = computed(() => install.installer.view === "done" && !install.installer.build);
const ready = computed(() => install.journey.done);
// From this browser the page itself writes the firmware once it is built: until it is on the screen, closing Tessera
// would let go of the cable's port and nothing would be written, so the page says to keep it open. Another page of
// Tessera is no harm (App.vue keeps this one), and one that was broken off is taken up again (useInstaller takeUp).
const tied = computed(() => install.installer.browser && install.flash.state.phase !== "done");
const paused = computed(() => install.installer.paused);
// The step it is at: the first that is not done.
const now = computed(() => install.journey.steps.find((step) => step.state !== "done")?.key ?? null);
const failed = computed(() => (!install.running && !install.ok && !paused.value) || install.journey.failed);
const waits = computed(() => install.job?.state === "queued");
const title = computed(() => {
  if (saved.value) return t("editor.installer.flow.saved_title", { name: name.value });
  if (ready.value) return t("editor.installer.flow.ready_title", { name: name.value });
  if (paused.value) return t("editor.installer.flow.resume_title", { name: name.value });
  if (!install.running && !install.ok) return t(install.download ? "editor.installer.progress.build_failed" : "editor.installer.progress.install_failed");
  if (install.arrival === "missing") return t("editor.installer.arrive.missing", { name: name.value });
  if (install.arrival === "failed") return t("editor.installer.flow.ha_ask_title", { name: name.value });
  if (waits.value) return t("editor.installer.progress.waiting");
  return t(`editor.installer.flow.now.${now.value === "write" && install.download ? "write_self" : now.value || "build"}`, { name: name.value });
});
const lead = computed(() => {
  if (saved.value) return t("editor.installer.detail.saved");
  if (ready.value) return t("editor.installer.flow.ready_lead");
  if (paused.value) return t("editor.installer.flow.resume_lead");
  if (!install.running && !install.ok) return install.progressDetail;
  if (install.arrival === "missing" || install.arrival === "failed") return "";
  if (waits.value) return install.progressDetail;
  if (now.value === "wifi" && install.installer.calibrate) return t("editor.installer.flow.lead.wifi_calibrate");
  return t(`editor.installer.flow.lead.${now.value === "write" && install.download ? "write_self" : now.value === "build" && quick.value ? "build_quick" : install.installer.browser && now.value === "build" ? "build_browser" : now.value || "build"}`);
});
const stepName = (key: string) => t(`editor.installer.flow.steps.${key === "write" && install.download ? "write_self" : key === "build" && quick.value ? "build_quick" : key}`);
// The tile breathes only while work goes on that says nothing of how far it is; one that waits for a person stands still.
const tileState = computed(() => ready.value ? "done" : failed.value ? "failed" : paused.value || (install.ok && install.download && now.value === "write") ? "still" : "busy");
const counted = computed(() => install.journey.steps.some((step) => step.state === "running" && step.percent !== null));
// The board's own steps, one page each, between "it works" and the last page. The page of a step stays until someone
// goes on from it (it shows what was done), so the steps that were passed are kept here, not read from their state.
const inv = useInventoryStore();
const passed = ref<string[]>([]);
const stepId = ref<string | null>(null);
watch(() => [ready.value, install.made?.steps] as const, () => {
  if (!ready.value || stepId.value) return;
  stepId.value = stepsToDo(install.made).find((step) => STEP_KINDS[step.kind] && !passed.value.includes(step.id))?.id ?? null;
}, { immediate: true });
const stepsDone = computed(() => (install.made?.steps || []).filter((step) => step.state === "done" && STEP_KINDS[step.kind]));
const boardStep = computed(() => (install.made?.steps || []).find((step) => step.id === stepId.value) || null);
// A chip that has its firmware may bring the next step: a SenseCAP Indicator finds its air sensors with it, restarts
// once and then speaks of the loose one's plug. So the screen is asked for a while, also when the person went on.
const ASK_MS = 3000, ASKS = 20;
const askScreen = useStepAsk(() => boardStep.value, () => install.made);
let alive = true, asking = false;
onBeforeUnmount(() => { alive = false; });
watch(() => boardStep.value?.kind === "chip_firmware" && boardStep.value.state === "done", async (chipDone) => {
  if (!chipDone || asking) return;
  asking = true;
  const known = (install.made?.steps || []).length;
  for (let n = 0; alive && n < ASKS && (install.made?.steps || []).length <= known; n++) {
    await new Promise((resolve) => setTimeout(resolve, ASK_MS));
    if (alive) await askScreen();
  }
  asking = false;
});
function stepPassed() {
  if (stepId.value) passed.value.push(stepId.value);
  stepId.value = stepsToDo(install.made).find((step) => STEP_KINDS[step.kind] && !passed.value.includes(step.id))?.id ?? null;
}
async function stepLater() {
  const screen = install.made, step = boardStep.value;
  stepPassed();
  if (!screen || !step || step.state !== "open") return;
  try {
    await send(`screens/${encodeURIComponent(screen.id)}/steps/${encodeURIComponent(step.id)}`, "POST", { answer: "later" });
    await inv.refresh(false);
  } catch (error) {
    ui.toast((error as Error).message);
  }
}
// Pages next: the screen's own page in the editor, with a first layout ready to go onto a screen that has no tiles.
// A person asked about another screen's unsaved changes may stay there, and then nothing opens.
async function toPages() {
  const made = install.made;
  if (!made) return ui.go("");
  await session.select(made.id);
  if (scr.selected === made.id && !made.layout?.tiles?.length) ui.autoLayoutOpen = true;
}
</script>

<template>
  <div v-if="boardStep" id="install-step" class="ob-body">
    <BoardStepView :step="boardStep" :screen="install.made" @later="stepLater" @next="stepPassed" />
  </div>
  <div v-else id="install-progress" class="ob-body follow" :class="{ ready, failed }">
    <!-- Kept without an installation: the screen as it will be. Anything else is one large tile that fills. -->
    <div v-if="saved" class="ob-hero" aria-hidden="true">
      <div class="ob-frame" :style="{ '--art-ratio': install.art.width / install.art.height }">
        <DeviceArt v-bind="install.art" :name="name" :lit="0" state="idle" />
      </div>
    </div>
    <div class="ob-step-words">
      <h1 v-if="saved" id="progress-title">{{ title }}</h1>
      <FillTile v-else :label="install.chosen?.name" :percent="install.journey.percent" :counted="counted" :state="tileState">
        <h1 id="progress-title">{{ title }}</h1>
      </FillTile>
      <p v-if="lead" id="progress-detail" class="ob-lead">{{ lead }}</p>
    </div>
    <!-- Ready: what is now true of it, each checked by Home Assistant, not assumed. -->
    <ul v-if="ready" class="ob-recap" id="ready-recap">
      <li v-for="key in ['wifi', 'ha', 'actions']" :key="key"><Icon name="check" />{{ t(`editor.installer.flow.recap.${key}`) }}</li>
      <li v-if="install.made?.area" id="ready-room"><Icon name="check" />{{ install.made.area }}</li>
      <!-- A step of the board that was done, now or before this installation, which passed its page by. -->
      <li v-for="step in stepsDone" :key="step.id" :data-step="step.id"><Icon name="check" />{{ t(`editor.steps.${step.id}.done_title`) }}</li>
    </ul>

    <!-- A file the person puts on the screen: the file and the three steps, until Home Assistant sees the screen. -->
    <div v-if="install.ok && install.download && now === 'write'" id="install-download" class="ob-ask plain">
      <FirmwareDownload :file="install.installer.file || ''" id="download-firmware" link-class="ob-go" error-class="ob-alert"><Icon name="tray-arrow-down" /></FirmwareDownload>
      <ol class="ob-howto" id="download-steps">
        <li><span><i18n-t keypath="editor.installer.download_steps.plug" scope="global"><template #bold><b>{{ t("editor.installer.download_steps.plug_bold") }}</b></template></i18n-t></span></li>
        <li><span><i18n-t keypath="editor.installer.download_steps.open" scope="global">
          <template #bold><b><i18n-t keypath="editor.installer.download_steps.open_bold" scope="global"><template #esphome_web><a :href="ESPHOME_WEB" target="_blank" rel="noopener">ESPHome Web</a></template></i18n-t></b></template>
        </i18n-t></span></li>
        <li><span><i18n-t :keypath="install.installer.calibrate ? 'editor.installer.download_steps.install_calibrate' : 'editor.installer.download_steps.install'" scope="global">
          <template #bold><b>{{ t("editor.installer.download_steps.install_bold") }}</b></template>
          <template #file>{{ install.image.name }}</template>
        </i18n-t></span></li>
      </ol>
      <small>{{ t("editor.installer.download_keep") }}</small>
    </div>
    <!-- On its way: the four steps with the one it is at. -->
    <template v-if="!saved && !ready">
      <ol class="ob-journey" id="follow-steps">
        <li v-for="step in install.journey.steps" :key="step.key" :class="step.state" :data-step="step.key">
          <span class="ob-journey-dot"><span v-if="step.state === 'running'" class="spin small"></span><Icon v-else-if="step.state === 'done'" name="check" /><Icon v-else-if="step.state === 'failed'" name="close" /></span>
          <span class="ob-journey-name">{{ stepName(step.key) }}</span>
          <span v-if="step.state === 'running' && step.percent !== null" class="ob-journey-pct">{{ step.percent }} %</span>
        </li>
      </ol>
      <p v-if="install.elapsed && install.running" class="ob-meta">{{ t("editor.installer.elapsed", { time: install.elapsed }) }}<template v-if="!tied"> · {{ t("editor.installer.flow.may_close") }}</template></p>
      <!-- From this browser the page itself writes the screen once it is built: closed or left, nothing is written. Said
           where nobody misses it, in red, for as long as it holds. -->
      <div v-if="tied && install.running" class="ob-alert" id="keep-open" role="alert">
        <h2><Icon name="alert-circle-outline" />{{ t("editor.installer.flow.keep_open_title") }}</h2>
        <p>{{ t("editor.installer.flow.keep_open") }}</p>
      </div>
    </template>

    <!-- The memory the build has (app 0.4.65): a slower build the person understands, or why it stopped. -->
    <div v-if="install.memory && !install.ok" class="ob-ask" :class="[install.memory.reason, { stopped: install.memory.reason === 'out' || install.memory.reason === 'limit' }]" id="memory-note" role="status">
      <h2><Icon name="alert-circle-outline" />{{ install.memory.title }}</h2>
      <p>{{ install.memory.text }}</p>
    </div>
    <BrowserFlash v-if="install.installer.browser && !ready" :state="install.flash.state" @every="install.retry(true)" />


    <!-- Not on the Wi-Fi after three minutes: the likely cause and the fix, with the installation again. -->
    <div v-if="install.arrival === 'missing'" class="ob-ask missing" id="arrive" role="status">
      <p>{{ t(install.chosen?.hotspot === false ? "editor.installer.arrive.no_hotspot" : "editor.installer.arrive.hotspot") }}</p>
      <p class="hint">{{ t("editor.installer.wifi.other_note") }}</p>
      <form class="arrive-form" id="arrive-wifi" novalidate @submit.prevent="install.fixWifi">
        <div class="field"><label class="f-label" for="fix_ssid">{{ t("editor.installer.wifi.ssid") }}</label><input id="fix_ssid" v-model="install.form.wifi_ssid" required autocomplete="off" /></div>
        <div class="field"><label class="f-label" for="fix_password">{{ t("editor.installer.wifi.password") }}</label><input id="fix_password" type="password" v-model="install.form.wifi_password" autocomplete="new-password" /></div>
        <button type="submit" class="btn primary" :disabled="install.fixing || install.flash.busy()"><span v-if="install.fixing" class="spin small"></span>{{ t("editor.installer.arrive.change") }}</button>
      </form>
    </div>
    <span v-else-if="install.arrival" class="sr-only" id="arrive" :class="install.arrival">{{ install.arrival }}</span>

    <!-- Home Assistant asked something only the person can answer: the steps by hand, with the screen's key. -->
    <div v-if="install.arrival === 'failed' || saved" class="ob-ask plain" id="key-more">
      <ol v-if="install.arrival === 'failed'" class="ob-howto" id="pair-steps">
        <li><span><i18n-t keypath="editor.installer.pairing.ha" scope="global"><template #bold><b>{{ t("editor.installer.pairing.ha_bold") }}</b></template><template #name>{{ name }}</template></i18n-t> <button type="button" class="btn quiet mini" @click="ui.openIntegrations">{{ t("editor.common.open_integrations") }}</button></span></li>
        <li><span><i18n-t keypath="editor.installer.pairing.key" scope="global"><template #bold><b>{{ t("editor.installer.pairing.key_bold") }}</b></template></i18n-t></span></li>
        <li><span><i18n-t keypath="editor.installer.pairing.actions" scope="global"><template #bold><b>{{ t("editor.installer.pairing.actions_bold") }}</b></template></i18n-t></span></li>
      </ol>
      <div class="key-box">
        <span>{{ t("editor.installer.api_key") }}</span><code id="api-key" ref="keyBox">{{ install.installer.apiKey || "" }}</code>
        <button type="button" class="btn quiet mini" id="copy-key" @click="ui.copyText(install.installer.apiKey || '', keyBox)">{{ t("editor.common.copy") }}</button>
      </div>
    </div>

    <details v-if="!saved && !ready" id="install-log-wrap" class="ob-log" :open="install.logOpen" @toggle="install.logOpen = ($event.target as HTMLDetailsElement).open">
      <summary><Icon name="code-braces" />{{ t(install.logOpen ? "editor.installer.hide_log" : "editor.installer.flow.show_log") }}<button v-if="install.logOpen" type="button" class="btn quiet mini" @click.prevent="ui.copyText(install.logs.join('\n'), null, 'log')">{{ t("editor.common.copy") }}</button></summary>
      <pre id="install-log" ref="logBox" class="log">{{ install.logs.join("\n") }}</pre>
    </details>

    <footer class="ob-foot">
      <template v-if="ready">
        <button type="button" class="ob-go" id="install-pages" @click="toPages">{{ t("editor.installer.flow.to_pages") }}</button>
        <button type="button" class="ob-quiet" id="install-close" @click="install.reset">{{ t("editor.installer.flow.another") }}</button>
      </template>
      <template v-else-if="paused">
        <button type="button" class="ob-go" id="install-resume" :disabled="install.flash.busy()" @click="install.retry()"><span v-if="install.flash.busy()" class="spin small"></span>{{ t("editor.installer.flow.resume_go") }}</button>
        <button type="button" class="ob-quiet" id="install-elsewhere" :disabled="install.flash.busy()" @click="install.askCable">{{ t("editor.installer.unfinished.other_cable") }}</button>
        <button type="button" class="ob-quiet" id="install-close" @click="install.close">{{ t("editor.installer.flow.resume_later") }}</button>
      </template>
      <template v-else-if="!install.running && !install.ok">
        <button type="button" class="ob-go" id="install-retry" @click="install.retry()">{{ t("editor.installer.retry") }}</button>
        <button v-if="quick && install.job?.state === 'failed'" type="button" class="ob-quiet" id="install-build" :disabled="install.flash.busy()" @click="install.buildInstead">{{ t("editor.installer.flow.way.build_instead") }}</button>
        <button type="button" class="ob-quiet" id="install-close" :disabled="install.flash.busy()" @click="install.startOverHere">{{ t("editor.installer.start_over") }}</button>
      </template>
      <template v-else-if="saved">
        <button type="button" class="ob-go" @click="install.close">{{ t("editor.installer.done") }}</button>
        <button type="button" class="ob-quiet" id="install-close" @click="install.reset">{{ t("editor.installer.flow.another") }}</button>
      </template>
      <button v-else-if="!tied" type="button" class="ob-quiet" id="install-close" @click="install.close">{{ t("editor.installer.flow.close_follow") }}</button>
    </footer>
  </div>
</template>
