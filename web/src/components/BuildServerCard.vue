<script setup lang="ts">
// The build servers (the add-on's build_server/, docs/BUILDS.md "On a build server"): faster computers that run ESPHome
// Desktop or ESPHome Device Builder and build the firmware. They stand in the person's order, which decides who builds
// (the first that is on, online and free), dragged or moved with the arrow keys as every list here; Home Assistant's own
// machine is the fixed last row. Each can be switched off for a while, and one of them always stays on. Every state comes
// from the live inventory (`build_servers`), so the card follows the add-on without asking.
import { computed, ref, watch } from "vue";
import { send } from "../api";
import { useBusy } from "../composables/useBusy";
import { useConfirm } from "../composables/useConfirm";
import { useSortableRows } from "../composables/useSortableRows";
import { t } from "../i18n";
import { onlyOneOn, waitingFor } from "../model/build-server";
import type { BuildServersView, BuildServerView } from "../types";
import BuildServerPairing from "./BuildServerPairing.vue";
import BuildServerRow from "./BuildServerRow.vue";
import Icon from "./ui/Icon.vue";
import UiSwitch from "./ui/UiSwitch.vue";
import { useBuildsStore } from "../stores/builds";
import { useInventoryStore } from "../stores/inventory";
import { useUiStore } from "../stores/ui";

const inv = useInventoryStore();
const builds = useBuildsStore();
const ui = useUiStore();
const { confirm } = useConfirm();
const { busy, run } = useBusy();
const T = (key: string, values: Record<string, unknown> = {}) => t(`editor.settings.build_server.${key}`, values);

const view = computed<BuildServersView | undefined>(() => inv.inventory.build_servers);
const servers = computed(() => view.value?.servers || []);
const only = computed(() => Boolean(view.value && onlyOneOn(view.value)));
/** One change, and the state the add-on answers with. */
async function change(path: string, method: "PUT" | "DELETE", body?: Record<string, unknown>) {
  try { inv.takeBuildServers(await run(() => send<BuildServersView>(path, method, body))); } catch (e: any) { ui.toast(e.message); }
}

// ---- The order ----
// The new order stands while the add-on is told of it.
const placed = ref<BuildServerView[] | null>(null);
const sort = useSortableRows<BuildServerView>({ rows: "#build-servers > .bs-sort", items: () => placed.value ?? servers.value, skip: "button, a", grip: ".grip",
  enabled: () => servers.value.length > 1, commit: async (list) => {
    placed.value = list;
    await change("build-servers", "PUT", { order: list.map((server) => server.id) });
    placed.value = null;
  } });
// By their ids: a row that is dragged still says what its server does now.
const shown = computed(() => (sort.live.value ?? placed.value ?? servers.value)
  .map((each) => servers.value.find((server) => server.id === each.id)).filter((server): server is BuildServerView => Boolean(server)));

// ---- Connecting one, and taking one off ----
const pairing = ref<{ again: BuildServerView | null } | null>(null);
// The person accepted Tessera on a server while this page waited: say so once.
watch(servers, (now, before) => {
  for (const server of now)
    if (server.state === "paired" && before.some((was) => was.id === server.id && was.state === "pending")) ui.toast(T("paired", { name: server.name }));
});
async function forget(server: BuildServerView, ask: boolean) {
  if (ask && !(await confirm(T("forget_confirm", { name: server.name }), { confirm: T("forget_go") }))) return;
  await change(`build-servers/${server.id}`, "DELETE");
}

// What Home Assistant's own machine compiles now.
const here = computed(() => builds.line.find((build) => build.state === "running" && build.stage === "compile" && build.where !== "server"));
const megabytes = (bytes: number) => Math.max(1, Math.round(bytes / 1e6));
</script>

<template>
  <section class="card build-server" id="build-server">
    <h2>{{ T("title") }}</h2>
    <p v-if="!view?.available" class="hint warn">{{ T("unavailable") }}</p>
    <template v-else>
      <p v-if="servers.length !== 1">{{ T(servers.length ? "order_hint" : "intro") }}</p>
      <div v-if="servers.length" id="build-servers" class="bs-list">
        <div v-for="(server, i) in shown" :key="server.id" class="bs-sort" :class="{ dragging: sort.drag.value.active && sort.drag.value.index === i }"
          role="group" :tabindex="shown.length > 1 ? 0 : undefined" :aria-label="shown.length > 1 ? T('move', { name: server.name, n: i + 1 }) : server.name"
          @pointerdown="sort.down($event, i)" @keydown="sort.key($event, i)">
          <BuildServerRow :server="server" :place="T(i ? 'then' : 'first')" :waiting="waitingFor(builds.line, server.id)" :movable="shown.length > 1" :only="only"
            :busy="busy" :esphome="view.esphome" :own="view.own.emoji" @enable="(enabled) => change(`build-servers/${server.id}`, 'PUT', { enabled })"
            @forget="(ask) => forget(server, ask)" @again="pairing = { again: server }" />
        </div>
        <div class="bs-row bs-here" :class="{ off: !view.here }" id="build-here">
          <div class="bs-line">
            <div class="bs-server">
              <small class="bs-place">{{ T("then") }}</small>
              <span class="bs-name">{{ T("here_name") }}</span>
              <small>{{ here ? T("building", { file: here.file || "", step: t("editor.update.building") }) : T(view.here ? "here_on" : "here_off") }}</small>
            </div>
            <span v-if="here" class="chip status good" role="status"><span class="dot"></span>{{ T("status.building") }}</span>
            <UiSwitch :model-value="view.here" :disabled="busy || (only && view.here)" :aria-label="T('here_name')" :title="only && view.here ? T('last_on') : undefined"
              @update:model-value="(on: boolean) => change('build-servers', 'PUT', { here: on })" />
          </div>
          <small v-if="only && view.here" class="bs-only">{{ T("last_on") }}</small>
        </div>
      </div>

      <BuildServerPairing v-if="pairing" :key="pairing.again?.id" :own="view.own" :again="pairing.again" @done="pairing = null" />
      <div v-else class="actions">
        <button type="button" id="build-server-connect" class="btn" :class="servers.length ? 'quiet' : 'primary'" @click="pairing = { again: null }"><Icon v-if="servers.length" name="plus" />{{ T(servers.length ? "another" : "connect") }}</button>
      </div>

      <template v-if="servers.length">
        <label class="bs-switch" for="build-server-symbols">
          <span class="sr-text"><b>{{ T("symbols") }}</b><small>{{ T("symbols_hint") }}</small></span>
          <UiSwitch id="build-server-symbols" :model-value="!!view.symbols" :disabled="busy" @update:model-value="(symbols: boolean) => change('build-servers', 'PUT', { symbols })" />
        </label>
        <div v-if="view.kept?.length" class="bs-kept" id="build-server-kept">
          <small>{{ T("symbols_kept") }}</small>
          <div class="actions">
            <a v-for="k in view.kept" :key="k.name" class="btn quiet mini" :href="`api/build-servers/symbols/${encodeURIComponent(k.name)}`" :download="`${k.name}.elf`"><Icon name="tray-arrow-down" />{{ T("symbols_file", { name: k.name, mb: megabytes(k.bytes) }) }}</a>
          </div>
        </div>
      </template>
    </template>
  </section>
</template>
