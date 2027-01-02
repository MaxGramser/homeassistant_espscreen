<script setup lang="ts">
// The part "Code and lock" of a screen's settings (docs/LOCK.md): its code, and once it has one what asks it, the whole
// screen after standby or the pages chosen here. Set here alone: the screen itself has no row for it. The digits stand in
// sight while they are typed, since nobody reads them back anywhere afterwards.
import { computed, nextTick, ref } from "vue";
import { t } from "../i18n";
import { askConfirm } from "../composables/useConfirm";
import { automaticPageIcon } from "../model/page-icon";
import { glyph } from "../model/topbar";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useLockStore } from "../stores/lock";
import Icon from "./ui/Icon.vue";
import UiSwitch from "./ui/UiSwitch.vue";

const lock = useLockStore(), doc = useDocumentStore(), entities = useEntitiesStore();
const word = (key: string, values: Record<string, unknown> = {}) => t(`editor.screen_settings.lock.${key}`, values);

const empty = () => ["", "", "", ""];
const digits = ref(empty()), boxes = ref<HTMLInputElement[]>([]), changing = ref(false);
const whole = computed(() => digits.value.every(Boolean));
const asking = computed(() => !lock.code || changing.value);
const notice = computed(() => (lock.offline ? word("offline") : lock.ready ? "" : word("update_first")));
const pages = computed(() => lock.pages.map(({ page, name }) => {
  const icon = entities.iconNamed(page.icon) ?? entities.iconNamed(automaticPageIcon(page, page.id === doc.document!.homePageId));
  return { id: page.id, name, glyph: icon?.cp ? glyph(icon.cp) : "" };
}));

// A box takes one digit and hands on; a code pasted into one fills the rest.
function typed(at: number, event: Event) {
  const box = event.target as HTMLInputElement, said = box.value.replace(/\D/g, "");
  const came = said.length > 1 && digits.value[at] ? said.replace(digits.value[at], "") : said;
  if (!came) { digits.value[at] = ""; box.value = ""; return; }
  [...came].slice(0, 4 - at).forEach((digit, i) => { digits.value[at + i] = digit; });
  box.value = digits.value[at];
  void nextTick(() => boxes.value[Math.min(3, at + came.length)]?.focus());
}
function back(at: number) { if (!digits.value[at] && at) boxes.value[at - 1]?.focus(); }
function change() { changing.value = true; void nextTick(() => boxes.value[0]?.focus()); }
function stop() { changing.value = false; digits.value = empty(); }
async function save() { if (whole.value && await lock.setCode(digits.value.join(""))) stop(); }
async function remove() {
  const detail = lock.names.length ? word("remove_detail", { names: lock.names.join(", ") }) : word("remove_idle");
  if (await askConfirm(word("remove_title"), { confirm: t("editor.common.remove"), danger: true, detail })) await lock.setCode(null);
}
</script>

<template>
  <p v-if="notice" class="notice lock-notice" role="status"><Icon :name="lock.offline ? 'information-outline' : 'update'" /><span class="notice-text">{{ notice }}</span></p>
  <section class="set-card lock-code" :class="{ faded: notice }" :inert="Boolean(notice)">
    <h4>{{ word("code") }}</h4>
    <form v-if="asking" class="code-new" autocomplete="off" @submit.prevent="save">
      <p class="lead">{{ word(changing ? "new_code" : "intro") }}</p>
      <div class="code-row">
        <div class="code-boxes" role="group" :aria-label="word('code')">
          <input v-for="(digit, i) in digits" :key="i" :ref="(el) => { if (el) boxes[i] = el as HTMLInputElement; }" class="code-box" type="text" inputmode="numeric"
            autocomplete="off" :value="digit" :aria-label="word('digit', { n: i + 1 })" @input="typed(i, $event)" @keydown.backspace="back(i)" />
        </div>
        <button v-if="changing" type="button" class="btn quiet" @click="stop">{{ t("editor.common.cancel") }}</button>
        <button type="submit" class="btn primary" id="lock-code-save" :disabled="!whole || lock.busy">{{ word("set_up") }}</button>
      </div>
    </form>
    <div v-else class="srow first">
      <span class="s-label"><span class="set-dots" aria-hidden="true"><i /><i /><i /><i /></span>{{ word("set") }}</span>
      <div class="s-control">
        <button type="button" class="btn quiet mini" id="lock-code-change" @click="change">{{ word("change") }}</button>
        <button type="button" class="btn danger mini" id="lock-code-remove" :disabled="lock.busy" @click="remove">{{ t("editor.common.remove") }}</button>
      </div>
    </div>
    <p v-if="!asking" class="hint">{{ word("forgot") }}</p>
  </section>

  <template v-if="lock.code && (lock.ready || lock.offline)">
    <p v-if="!lock.names.length" class="notice good" id="lock-choose"><Icon name="lock-outline" /><span class="notice-text">{{ word("choose_now") }}</span></p>
    <section class="set-card">
      <h4>{{ word("screen_title") }}</h4>
      <div class="srow first">
        <span class="s-label tx"><label for="lock-screen">{{ word("screen_label") }}</label><small>{{ lock.when }}</small></span>
        <div class="s-control"><UiSwitch id="lock-screen" :model-value="lock.wholeScreen" @update:model-value="lock.setScreen" /></div>
      </div>
      <p class="hint">{{ word("above") }}</p>
    </section>
    <section class="set-card">
      <h4>{{ word("pages_title") }}</h4>
      <div v-for="(page, i) in pages" :key="page.id" class="srow lock-page" :class="{ first: !i }">
        <span class="s-label"><span class="mdi page-glyph" aria-hidden="true">{{ page.glyph }}</span><label :for="`lock-page-${page.id}`">{{ page.name }}</label></span>
        <div class="s-control"><UiSwitch :id="`lock-page-${page.id}`" :model-value="lock.locked(page.id)" @update:model-value="(on: boolean) => lock.setPage(page.id, on)" /></div>
      </div>
      <p class="hint">{{ word("pages_hint") }}</p>
    </section>
    <p class="hint foot">{{ word("cable") }}</p>
  </template>
</template>

<style scoped>
.srow.first { border-top: 0; }
.faded { opacity: 0.5; }
.notice { margin: 0; }
.lead { margin: 0 0 12px; color: var(--ink-2); font-size: 13px; line-height: 1.5; }
.code-row { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; padding-bottom: 8px; }
.code-boxes { display: flex; gap: 8px; margin-right: auto; }
.code-box { width: 44px; height: 50px; padding: 0; text-align: center; font-size: 22px; font-weight: 500; border-radius: 10px; }
.s-label { display: flex; align-items: center; gap: 10px; }
.s-label.tx { display: grid; gap: 2px; }
.s-label.tx label { font-weight: 500; color: var(--ink); }
.set-dots { display: inline-flex; gap: 5px; }
.set-dots i { width: 9px; height: 9px; border-radius: 50%; background: var(--ink); }
.s-control { display: flex; align-items: center; gap: 8px; }
.page-glyph { font-size: 18px; color: var(--muted); }
.foot { margin: -8px 4px 0; }
</style>
