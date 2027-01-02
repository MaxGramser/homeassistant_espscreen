<script setup lang="ts">
// One build server in the list (BuildServerCard): its place in the order, whether it is there, what it builds now or how
// its last build went, how many builds wait for it, and its switch. Off, it stays in the list and gets no new builds. A
// server that is away is said calmly (model/build-server.ts serverStatus); one that has to be paired again or updated
// says what to do. A server on another ESPHome than Tessera's is fine as it is, since it installs Tessera's beside its own.
import { computed } from "vue";
import { t } from "../i18n";
import { needsUpdate, serverStatus } from "../model/build-server";
import type { BuildServerView, Fingerprint } from "../types";
import Icon from "./ui/Icon.vue";
import UiSwitch from "./ui/UiSwitch.vue";

const props = defineProps<{ server: BuildServerView; place: string; waiting: number; movable: boolean; only: boolean; busy: boolean; esphome: string; own: Fingerprint }>();
const emit = defineEmits<{ enable: [on: boolean]; forget: [ask: boolean]; again: [] }>();

const UPDATING = "https://github.com/MaxGramser/homeassistant_espscreen/blob/main/docs/BUILDS.md#when-it-builds-here-instead";
const T = (key: string, values: Record<string, unknown> = {}) => t(`editor.settings.build_server.${key}`, values);
const pending = computed(() => props.server.state === "pending");
const status = computed(() => serverStatus(props.server));
const broken = computed(() => ["refused", "mismatch"].includes(props.server.connection));
const versions = computed(() => {
  const ours = props.esphome, theirs = props.server.esphome;
  return !ours || !theirs ? "" : ours === theirs ? T("version_same", { version: ours }) : T("version_other", { ours, theirs });
});
const duration = (seconds = 0) => (seconds >= 60 ? T("minutes", { m: Math.floor(seconds / 60), s: seconds % 60 }) : T("seconds", { s: seconds }));
// The one line under its name.
const line = computed(() => {
  const { building, last, name, enabled, connection } = props.server;
  if (building) return T("building", { file: building.file, step: t(`editor.build.server.${building.phase}`, { name }) });
  if (!enabled) return T("off");
  if (connection === "offline") return T("offline_text");
  if (!last) return "";
  if (last.where === "here") return T("last_here", { file: last.file, reason: t(`editor.build.server.fallback.${last.reason}`) });
  return last.failed ? T("last_failed", { file: last.file }) : T("last_server", { file: last.file, time: duration(last.seconds) });
});
const names = (print: Fingerprint) => print.map((e) => e.name).join(", ");
</script>

<template>
  <div class="bs-row" :class="{ off: !pending && !server.enabled }" :data-server="server.id">
    <div class="bs-line">
      <Icon v-if="movable" name="drag-vertical" class="grip" />
      <div class="bs-server">
        <small class="bs-place">{{ place }}</small>
        <span class="bs-name">{{ server.name }}</span>
        <small :title="versions">{{ server.host }}:{{ server.port }}<template v-if="server.esphome"> · ESPHome {{ server.esphome }}</template></small>
      </div>
      <div class="bs-controls">
        <span class="chip status" :class="status.kind" role="status"><span class="dot"></span>{{ status.text }}</span>
        <UiSwitch v-if="!pending" :model-value="server.enabled" :disabled="busy || (only && server.enabled)" :aria-label="`${server.name}: ${T('send')}`"
          :title="only && server.enabled ? T('last_on') : undefined" @update:model-value="(on: boolean) => emit('enable', on)" />
        <button v-if="!pending" type="button" class="icon-btn" data-action="forget" :disabled="busy" :aria-label="`${T('forget')}: ${server.name}`" :title="T('forget')"
          @click="emit('forget', true)"><Icon name="close" /></button>
      </div>
    </div>

    <div v-if="pending" class="bs-wait">
      <p><span class="spin small" aria-hidden="true"></span><b>{{ T("wait_title", { name: server.name }) }}</b></p>
      <p>{{ T("wait_text") }}</p>
      <div class="fingerprint" :aria-label="names(own)"><span v-for="(e, i) in own" :key="i" :title="e.name">{{ e.emoji }}</span></div>
      <small>{{ names(own) }}</small>
      <div class="actions"><button type="button" class="btn quiet" :disabled="busy" @click="emit('forget', false)">{{ T("cancel") }}</button></div>
    </div>
    <template v-else>
      <small v-if="line" class="bs-says">{{ line }}</small>
      <small v-if="only && server.enabled" class="bs-only">{{ T("last_on") }}</small>
      <small v-if="waiting" class="bs-waiting">{{ T("waiting", { n: waiting }) }}</small>
      <div v-if="broken" class="bs-problem">
        <Icon name="alert-circle-outline" />
        <span>{{ T(`${server.connection}_text`, { name: server.name }) }}</span>
        <button type="button" class="btn quiet mini" :disabled="busy" @click="emit('again')">{{ T("pair_again") }}</button>
      </div>
      <div v-if="needsUpdate(server)" class="bs-problem bs-update" role="status">
        <Icon name="alert-circle-outline" />
        <span>
          {{ T("update_text", { name: server.name, ours: esphome }) }}
          <a :href="UPDATING" target="_blank" rel="noopener">{{ T("update_how") }}</a>
          <small v-if="server.last?.detail" class="bs-said">{{ server.last.detail }}</small>
        </span>
      </div>
    </template>
  </div>
</template>
