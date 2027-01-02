<script setup lang="ts">
// Connecting a build server (BuildServerCard): where it is, then its fingerprint to compare, then, unless a headless
// server's one-time key let Tessera in at once, the wait in its row for the person to accept Tessera on it.
// `again`: a server that is in the list and has to be paired anew.
import { ref } from "vue";
import { send } from "../api";
import { useBusy } from "../composables/useBusy";
import { t } from "../i18n";
import type { BuildServerPreview, BuildServersView, BuildServerView, Fingerprint } from "../types";
import { useInventoryStore } from "../stores/inventory";
import { useUiStore } from "../stores/ui";

const props = defineProps<{ own: { emoji: Fingerprint }; again?: BuildServerView | null }>();
const emit = defineEmits<{ done: [] }>();
const inv = useInventoryStore();
const ui = useUiStore();
const { busy, run } = useBusy();

const DOCS = "https://github.com/MaxGramser/homeassistant_espscreen/blob/main/docs/BUILDS.md#on-a-build-server";
const HEADLESS = "esphome-device-builder --remote-build-only <folder>";

const step = ref<"address" | "check">("address");
const host = ref(props.again?.host ?? "");
const port = ref(String(props.again?.port ?? 6055));
const key = ref("");
const found = ref<BuildServerPreview | null>(null);
const problem = ref("");

async function lookUp() {
  problem.value = "";
  try {
    found.value = await run(() => send<BuildServerPreview>("build-servers/preview", "POST", { host: host.value.trim(), port: port.value.trim() }));
    step.value = "check";
  } catch (e: any) { problem.value = e.message; }
}
async function pair() {
  const at = found.value, was = props.again;
  if (!at) return;
  problem.value = "";
  try {
    let next = await run(() => send<BuildServersView>("build-servers/pair", "POST", { host: at.host, port: at.port, key: at.needs_key ? key.value.trim() : undefined }));
    // Installed anew it has another key, so it came as another server: the old one goes.
    const server = next.servers.find((each) => at.pin.startsWith(each.id));
    if (was && server && server.id !== was.id) next = await run(() => send<BuildServersView>(`build-servers/${was.id}`, "DELETE"));
    inv.takeBuildServers(next);
    if (server?.state === "paired") ui.toast(t("editor.settings.build_server.paired", { name: server.name }));
    emit("done");
  } catch (e: any) { problem.value = e.message; }
}
const names = (print: Fingerprint) => print.map((e) => e.name).join(", ");
</script>

<template>
  <form v-if="step === 'address'" class="bs-form" @submit.prevent="lookUp">
    <div class="bs-address">
      <div class="field">
        <label class="f-label" for="build-server-host">{{ t("editor.settings.build_server.address") }}</label>
        <input id="build-server-host" v-model="host" type="text" inputmode="url" autocomplete="off" spellcheck="false" placeholder="192.168.1.20" required />
      </div>
      <div class="field bs-port">
        <label class="f-label" for="build-server-port">{{ t("editor.settings.build_server.port") }}</label>
        <input id="build-server-port" v-model="port" type="text" inputmode="numeric" autocomplete="off" />
      </div>
    </div>
    <small>{{ t("editor.settings.build_server.address_hint") }}</small>
    <p v-if="problem" class="hint warn" id="build-server-problem" role="alert">{{ problem }}</p>
    <details class="bs-how">
      <summary>{{ t("editor.settings.build_server.how_title") }}</summary>
      <ul>
        <li>{{ t("editor.settings.build_server.how_desktop") }}</li>
        <li>{{ t("editor.settings.build_server.how_builder") }}</li>
        <i18n-t keypath="editor.settings.build_server.how_headless" tag="li" scope="global"><template #command><code>{{ HEADLESS }}</code></template></i18n-t>
      </ul>
      <a :href="DOCS" target="_blank" rel="noopener">{{ t("editor.settings.build_server.how_link") }}</a>
    </details>
    <div class="actions">
      <button type="submit" id="build-server-look" class="btn primary" :disabled="busy || !host.trim()"><span v-if="busy" class="spin small" aria-hidden="true"></span>{{ busy ? t("editor.settings.build_server.looking") : t("editor.settings.build_server.look_up") }}</button>
      <button type="button" class="btn quiet" :disabled="busy" @click="emit('done')">{{ t("editor.settings.build_server.cancel") }}</button>
    </div>
  </form>

  <form v-else-if="step === 'check' && found" class="bs-form" id="build-server-check" @submit.prevent="pair">
    <div class="bs-server">
      <span class="bs-name">{{ t("editor.settings.build_server.check_title") }}</span>
      <small>{{ t("editor.settings.build_server.check_text", { name: found.name, version: found.esphome || "?" }) }} · {{ found.host }}:{{ found.port }}</small>
    </div>
    <div class="field">
      <span class="f-label">{{ t("editor.settings.build_server.server_emoji") }}</span>
      <div class="fingerprint big" :aria-label="names(found.emoji)"><span v-for="(e, i) in found.emoji" :key="i" :title="e.name">{{ e.emoji }}</span></div>
      <small>{{ names(found.emoji) }}</small>
    </div>
    <small>{{ t("editor.settings.build_server.check_hint") }}</small>
    <div v-if="found.needs_key" class="field">
      <label class="f-label" for="build-server-key">{{ t("editor.settings.build_server.key") }}</label>
      <input id="build-server-key" v-model="key" type="text" autocomplete="off" spellcheck="false" placeholder="ABCD-EFGH-JKLM-NPQR" required />
      <small>{{ t("editor.settings.build_server.key_hint") }}</small>
    </div>
    <div v-else class="field">
      <span class="f-label">{{ t("editor.settings.build_server.own_emoji") }}</span>
      <div class="fingerprint" :aria-label="names(own.emoji)"><span v-for="(e, i) in own.emoji" :key="i" :title="e.name">{{ e.emoji }}</span></div>
      <small>{{ t("editor.settings.build_server.own_emoji_hint") }}</small>
    </div>
    <p v-if="problem" class="hint warn" role="alert">{{ problem }}</p>
    <div class="actions">
      <button type="submit" id="build-server-pair" class="btn primary" :disabled="busy || (found.needs_key && !key.trim())"><span v-if="busy" class="spin small" aria-hidden="true"></span>{{ busy ? t("editor.settings.build_server.pairing") : t("editor.settings.build_server.pair") }}</button>
      <button type="button" class="btn quiet" :disabled="busy" @click="step = 'address'">{{ t("editor.settings.build_server.back") }}</button>
    </div>
  </form>
</template>
