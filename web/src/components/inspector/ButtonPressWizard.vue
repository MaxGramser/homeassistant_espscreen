<script setup lang="ts">
// What one press of a button, or of any other tile (TilePresses.vue), does (docs/BUTTON.md), set one question at a time so the many actions of Home Assistant
// never stand in the way: what kind of thing (a device, a scene, a script, an automation, a button entity, or the
// screen's own: a page, back, page 1, the settings, standby), then which one (the house's entities by room, searchable,
// or a page), then for a device what to do with it (the actions Home Assistant offers for that entity, under its own
// names: the usual ones first, a value only when asked for), and last, after an action, where the screen goes. Closed,
// it says in two lines what the press does. What it stores is what button.validate (the add-on) keeps.
import { computed, nextTick, onMounted, ref, watch } from "vue";
import { t } from "../../i18n";
import type { ButtonLocal, ButtonPress, EntityAction } from "../../types";
import { kindOf } from "../../model/button";
import { domainInfo } from "../../model/layout";
import type { IconName } from "../../model/ui-icons";
import Icon from "../ui/Icon.vue";
import UiSegmented from "../ui/UiSegmented.vue";
import UiSelect from "../ui/UiSelect.vue";
import { useEntitiesStore } from "../../stores/entities";
import { useInventoryStore } from "../../stores/inventory";

// `own`: what a press may do that is the tile's own (its card, its On / off, nothing), on a tile that is no button.
// `asking`: open at once, on its first question.
const props = defineProps<{ modelValue?: ButtonPress; which: "tap" | "hold"; pages: [string, string][]; own?: ButtonLocal[]; asking?: boolean }>();
const emit = defineEmits<{ "update:modelValue": [press: ButtonPress | undefined]; close: [] }>();
const entities = useEntitiesStore();
const inv = useInventoryStore();

// ---- The kinds, as a person thinks of them ----
type Kind = "device" | "scene" | "script" | "automation" | "press" | "page" | "back" | "home" | "settings" | "standby" | "card" | "toggle" | "custom" | "none";
const HOUSE: Kind[] = ["device", "scene", "script", "automation", "press"];
const SCREEN: Kind[] = ["page", "back", "home", "settings", "standby"];
const ICONS: Record<Kind, IconName> = { device: "tune-variant", scene: "auto-fix", script: "play", automation: "flash", press: "gesture-tap",
  page: "view-column-outline", back: "arrow-left", home: "home-outline", settings: "cog-outline", standby: "weather-night", card: "eye-outline", toggle: "swap-horizontal", custom: "hammer-wrench", none: "close" };
// The entities each kind offers. A device is anything with actions of its own that a key would sensibly run.
const DOMAINS: Partial<Record<Kind, string[]>> = {
  device: ["light", "switch", "fan", "cover", "media_player", "climate", "lock", "vacuum", "lawn_mower", "valve", "siren", "humidifier", "water_heater",
    "input_boolean", "input_number", "input_select", "input_datetime", "select", "number", "remote", "alarm_control_panel", "camera", "timer", "counter",
    "todo", "notify", "text", "input_text", "group"],
  scene: ["scene"], script: ["script"], automation: ["automation"], press: ["button", "input_button"],
};
// The kinds that run one known action on their entity, with no question after it.
const RUNS: Partial<Record<Kind, (entity: string) => string>> = {
  scene: () => "scene.turn_on", script: () => "script.turn_on", automation: () => "automation.trigger", press: (e) => `${e.split(".")[0]}.press`,
};

// ---- What it does now ----
const entityOf = (id?: string) => (id ? inv.inventory.entities.find((e) => e.id === id) : undefined);
const nameOf = (id?: string) => entityOf(id)?.name || id || "";
const pageName = (id?: string) => props.pages.find(([key]) => key === id)?.[1] ?? "";
watch(() => props.modelValue?.target, (target) => { if (target && entities.entityActions[target] === undefined) void entities.loadEntityActions(target); }, { immediate: true });
const summary = computed<{ icon: IconName; what: string; detail?: string; then?: string }>(() => {
  const press = props.modelValue;
  if (!press) return { icon: "close", what: t("editor.tile.button.kinds.none") };
  const then = press.action && press.page ? t("editor.tile.button.wizard.then_line", { page: pageName(press.page) }) : undefined;
  if (press.action) {
    const kind = kindOf(press);
    const entity = entityOf(press.target);
    const detail = press.target ? [nameOf(press.target), entity?.area].filter(Boolean).join(" · ") : undefined;
    if (kind !== "custom") return { icon: ICONS[(kind in ICONS ? kind : "device") as Kind], what: t(`editor.tile.button.kinds.${kind}`), detail, then };
    if (!press.target) return { icon: "hammer-wrench", what: t("editor.tile.button.kinds.custom"), detail: press.action, then };
    const known = entities.entityActions[press.target]?.find((a) => a.action === press.action);
    return { icon: "tune-variant", what: known?.name || press.action, detail, then };
  }
  if (press.local) return { icon: ICONS[press.local], what: t(`editor.tile.button.kinds.${press.local}`) };
  return { icon: "view-column-outline", what: t("editor.tile.button.kinds.page"), detail: pageName(press.page) };
});

// ---- The wizard ----
const open = ref(false);
type Step = "kind" | "page" | "entity" | "action" | "then";
const step = ref<Step>("kind");
const kind = ref<Kind | null>(null);
const entity = ref("");
const action = ref<EntityAction | null>(null);
const data = ref<Record<string, unknown>>({});
const shown = ref<string[]>([]);
const search = ref("");
const searchInput = ref<HTMLInputElement | null>(null);
const advanced = ref({ action: "", data: "" });
const wrong = ref(false);
const pending = ref<ButtonPress | null>(null);
const moreActions = ref(false);
const opened = ref<string[]>([]);

function start() {
  open.value = true; step.value = "kind"; kind.value = null; entity.value = ""; action.value = null; data.value = {}; shown.value = [];
  search.value = ""; pending.value = null; moreActions.value = false;
}
function close() { open.value = false; emit("close"); }
onMounted(() => { if (props.asking) start(); });
function go(next: Step) {
  step.value = next;
  if (next === "entity") void nextTick(() => searchInput.value?.focus());
}
function pickKind(next: Kind) {
  kind.value = next; search.value = "";
  if (props.own?.includes(next as ButtonLocal)) { emit("update:modelValue", { local: next as ButtonLocal }); return close(); }
  if (next === "none") { emit("update:modelValue", undefined); return close(); }
  if (next === "back" || next === "home" || next === "settings" || next === "standby") { emit("update:modelValue", { local: next }); return close(); }
  if (next === "page") return go("page");
  if (next === "custom") {
    const was = props.modelValue;
    advanced.value = { action: was?.action ?? "", data: was?.data ? JSON.stringify(was.data, null, 2) : "" };
    wrong.value = false;
    return go("action");
  }
  go("entity");
}
function pickPage(id: string) { emit("update:modelValue", { page: id }); close(); }

// Which one: the kind's entities, by room. What is typed narrows them word by word by name, room, device or id, as Home
// Assistant's own entity picker searches.
const noRoom = computed(() => t("editor.tile.button.wizard.no_room"));
const rooms = computed(() => {
  const domains = DOMAINS[kind.value as Kind] ?? [];
  const words = search.value.trim().toLowerCase().split(/\s+/).filter(Boolean);
  const found = inv.inventory.entities.filter((e) => domains.includes(e.id.split(".")[0]) && !e.hidden && !e.category)
    .filter((e) => words.every((w) => `${e.name} ${e.area ?? ""} ${e.device ?? ""} ${e.id}`.toLowerCase().includes(w)));
  const byRoom = new Map<string, typeof found>();
  for (const e of found) byRoom.set(e.area || noRoom.value, [...(byRoom.get(e.area || noRoom.value) ?? []), e]);
  return [...byRoom.entries()]
    .sort(([a], [b]) => (a === noRoom.value ? 1 : b === noRoom.value ? -1 : a.localeCompare(b)))
    .map(([room, list]) => ({ room, list: list.sort((a, b) => (a.name || a.id).localeCompare(b.name || b.id)) }));
});
function pickEntity(id: string) {
  entity.value = id;
  const runs = RUNS[kind.value as Kind];
  if (runs) return finishAction({ action: runs(id), target: id });
  action.value = null; data.value = {}; shown.value = []; moreActions.value = false; opened.value = [];
  if (entities.entityActions[id] === undefined) void entities.loadEntityActions(id);
  go("action");
}

// What to do with the device: its own actions, the usual three first; the integration's and Home Assistant's general
// ones only when asked for.
const USUAL = ["toggle", "turn_on", "turn_off"];
const actions = computed(() => {
  const list = entities.entityActions[entity.value];
  if (!list) return { own: list, more: [] as EntityAction[] };
  const domain = entity.value.split(".")[0];
  const rank = (a: EntityAction) => { const n = USUAL.indexOf(a.action.split(".")[1]); return n < 0 ? USUAL.length : n; };
  const own = list.filter((a) => a.action.startsWith(`${domain}.`)).sort((a, b) => rank(a) - rank(b));
  return { own: own.length ? own : list, more: own.length ? list.filter((a) => !a.action.startsWith(`${domain}.`)) : [] };
});
function pickAction(next: EntityAction) {
  action.value = next; opened.value = [];
  const was = props.modelValue;
  data.value = was?.action === next.action && was.target === entity.value && was.data ? { ...was.data } : {};
  shown.value = next.fields.filter((f) => f.required || data.value[f.key] !== undefined).map((f) => f.key);
  if (!next.fields.length) finishAction({ action: next.action, target: entity.value });
}
type Field = EntityAction["fields"][number];
const selectorOf = (field: Field) => Object.keys(field.selector || {})[0] || "text";
const configOf = (field: Field) => (field.selector || {})[selectorOf(field)] || {};
function choicesOf(field: Field): [string, string][] | null {
  const config = configOf(field), label = (value: string, own?: string) => field.labels?.[value] ?? own ?? value;
  if (Array.isArray(field.options)) return field.options.map((o) => [o, label(o)]);
  if (selectorOf(field) === "select" && Array.isArray(config.options) && !config.multiple)
    return config.options.map((o: any) => (o && typeof o === "object" ? [String(o.value), label(String(o.value), o.label)] : [String(o), label(String(o))]));
  return null;
}
// A number with both ends is a slider, as Home Assistant draws it unless the selector asks for a box; a colour
// temperature is one too, over what the light can do (the app fills its range in) or Home Assistant's own ends.
const KELVIN = { min: 2000, max: 6500 };
function rangeOf(field: Field): { min: number; max: number; step: number | "any"; unit: string } | null {
  const config = configOf(field), kind = selectorOf(field);
  if (kind === "color_temp") {
    const kelvin = config.unit === "kelvin";
    return { min: Number(config.min ?? (kelvin ? KELVIN.min : config.min_mireds ?? 153)), max: Number(config.max ?? (kelvin ? KELVIN.max : config.max_mireds ?? 500)),
      step: kelvin ? 50 : 1, unit: kelvin ? "K" : "mired" };
  }
  if (kind !== "number" || config.min === undefined || config.max === undefined || config.mode === "box") return null;
  return { min: Number(config.min), max: Number(config.max), step: config.step === "any" ? "any" : Number(config.step) || 1, unit: config.unit_of_measurement || "" };
}
// The entities a field that asks for one offers: those of its selector's domains.
function entitiesFor(field: Field): [string, string][] {
  const wanted = configOf(field).domain, domains = Array.isArray(wanted) ? wanted : wanted ? [wanted] : null;
  return inv.inventory.entities.filter((e) => !domains || domains.includes(e.id.split(".")[0]))
    .map((e) => [e.id, e.area ? `${e.name || e.id} · ${e.area}` : e.name || e.id] as [string, string]).sort((a, b) => a[1].localeCompare(b[1]));
}
const shownFields = computed(() => (action.value?.fields ?? []).filter((f) => shown.value.includes(f.key)));
// The values to switch on: Home Assistant's usual ones, then each section it shows folded, by its name, when asked for.
const hiddenFields = computed(() => (action.value?.fields ?? []).filter((f) => !shown.value.includes(f.key) && (!f.more || opened.value.includes(f.section ?? ""))));
const foldedSections = computed(() => {
  const found = new Map<string, number>();
  for (const f of action.value?.fields ?? [])
    if (f.more && !shown.value.includes(f.key) && !opened.value.includes(f.section ?? "")) found.set(f.section ?? "", (found.get(f.section ?? "") ?? 0) + 1);
  return [...found.entries()];
});
// A value switched on starts where Home Assistant starts it (ha-service-control.ts, getSelectorFallbackValue): the
// field's default, else its selector's own: off, the constant, a number's lowest, a colour temperature's warmest. A
// colour has none there; here it starts white, which its picker shows.
function startOf(field: Field): unknown {
  if (field.default !== undefined) return field.default;
  const config = configOf(field);
  switch (selectorOf(field)) {
    case "boolean": return false;
    case "constant": return config.value;
    case "number": return config.min ?? 0;
    case "color_temp": return rangeOf(field)!.min;
    case "color_rgb": return [255, 255, 255];
    default: return undefined;
  }
}
function addField(field: Field) {
  shown.value = [...shown.value, field.key];
  if (data.value[field.key] === undefined) setField(field.key, startOf(field));
}
function dropField(field: Field) { shown.value = shown.value.filter((key) => key !== field.key); setField(field.key, undefined); }
function setField(key: string, value: unknown) {
  const next = { ...data.value };
  if (value === undefined || value === "") delete next[key]; else next[key] = value;
  data.value = next;
}
function onText(field: Field, raw: string) {
  const text = raw.trim();
  if (!text) return setField(field.key, undefined);
  if (selectorOf(field) === "text") return setField(field.key, raw);
  try { setField(field.key, JSON.parse(text)); } catch { setField(field.key, raw); }
}
const textOf = (value: unknown) => (value === undefined ? "" : typeof value === "string" ? value : JSON.stringify(value));
const toHex = (value: unknown) => (Array.isArray(value) && value.length === 3 ? "#" + value.map((c) => Math.max(0, Math.min(255, Number(c) || 0)).toString(16).padStart(2, "0")).join("") : "#ffffff");
const missing = computed(() => (action.value?.fields ?? []).filter((f) => f.required && data.value[f.key] === undefined));
function confirmAction() {
  if (!action.value || missing.value.length) return;
  finishAction({ action: action.value.action, target: entity.value, ...(Object.keys(data.value).length ? { data: { ...data.value } } : {}) });
}
// Anything else, for who knows Home Assistant's actions: its domain.action and its data as JSON, on the entity it had.
function confirmAdvanced() {
  const name = advanced.value.action.trim();
  if (!/^[a-z0-9_]+\.[a-z0-9_]+$/.test(name)) { wrong.value = true; return; }
  try {
    const parsed = advanced.value.data.trim() ? JSON.parse(advanced.value.data) : undefined;
    if (parsed !== undefined && (typeof parsed !== "object" || Array.isArray(parsed) || parsed === null)) throw new Error("not an object");
    wrong.value = false;
    finishAction({ action: name, ...(props.modelValue?.target ? { target: props.modelValue.target } : {}), ...(parsed ? { data: parsed } : {}) });
  } catch { wrong.value = true; }
}

// After an action: stay, or go to a page. The action is stored as soon as it is known, so the last question is only an
// extra: whoever leaves it open has an action that works. The same action chosen again keeps the page it went to.
function finishAction(press: ButtonPress) {
  const was = props.modelValue;
  const page = was && was.action === press.action && was.target === press.target ? was.page : undefined;
  pending.value = press;
  emit("update:modelValue", { ...press, ...(page ? { page } : {}) });
  go("then");
}
function finish(page?: string) {
  if (pending.value && page !== props.modelValue?.page) emit("update:modelValue", { ...pending.value, ...(page ? { page } : {}) });
  close();
}
function back() {
  if (step.value === "then") {
    if (kind.value === "custom") go("action");
    else if (RUNS[kind.value as Kind]) go("entity");
    else { if (!action.value?.fields.length) action.value = null; go("action"); }
  } else if (step.value === "action" && kind.value !== "custom" && action.value) action.value = null;
  else if (step.value === "action" && kind.value !== "custom") go("entity");
  else go("kind");
}
const place = computed(() => ({ kind: 1, page: 2, entity: 2, action: 3, then: 4 })[step.value]);
const steps = computed(() => (kind.value === "page" ? 2 : kind.value === "custom" ? 3 : RUNS[kind.value as Kind] ? 3 : 4));
const title = computed(() => {
  if (step.value === "kind") return t(`editor.tile.button.wizard.ask_${props.which}`);
  if (step.value === "page") return t("editor.tile.button.wizard.which_page");
  if (step.value === "entity") return t(`editor.tile.button.wizard.which.${kind.value}`);
  if (step.value === "action") return kind.value === "custom" ? t("editor.tile.button.wizard.kinds.custom") : nameOf(entity.value);
  return t("editor.tile.button.wizard.and_then");
});
</script>

<template>
  <div class="wiz">
    <button v-if="!open" type="button" class="wiz-summary" @click="start">
      <span class="wiz-badge"><Icon :name="summary.icon" /></span>
      <span class="wiz-says">
        <b>{{ summary.what }}</b>
        <small v-if="summary.detail">{{ summary.detail }}</small>
        <small v-if="summary.then" class="wiz-then">{{ summary.then }}</small>
      </span>
      <span class="wiz-change">{{ t("editor.tile.button.wizard.change") }}</span>
    </button>

    <div v-else class="wiz-panel" role="group" :aria-label="title">
      <div class="wiz-head">
        <button v-if="step !== 'kind'" type="button" class="wiz-icon" :aria-label="t('editor.tile.button.wizard.back')" @click="back"><Icon name="chevron-left" /></button>
        <b class="wiz-title">{{ title }}</b>
        <span class="wiz-dots" aria-hidden="true"><i v-for="n in steps" :key="n" :class="{ on: n <= place }"></i></span>
        <button type="button" class="wiz-icon" :aria-label="t(step === 'then' ? 'editor.common.done' : 'editor.tile.button.wizard.cancel')" @click="close"><Icon name="close" /></button>
      </div>

      <!-- 1 · What kind of thing -->
      <template v-if="step === 'kind'">
        <template v-if="own?.length">
          <small class="wiz-group">{{ t("editor.tile.press.this_tile") }}</small>
          <div class="wiz-cards">
            <button v-for="k in own" :key="k" type="button" class="wiz-card small" :class="`wiz-kind-${k}`" @click="pickKind(k)">
              <Icon :name="ICONS[k]" /><b>{{ t(`editor.tile.button.kinds.${k}`) }}</b>
            </button>
          </div>
        </template>
        <small class="wiz-group">{{ t("editor.tile.button.wizard.in_house") }}</small>
        <div class="wiz-cards one">
          <button v-for="k in HOUSE" :key="k" type="button" class="wiz-card" :class="`wiz-kind-${k}`" @click="pickKind(k)">
            <span class="wiz-ico"><Icon :name="ICONS[k]" /></span><b>{{ t(`editor.tile.button.wizard.kinds.${k}`) }}</b><small>{{ t(`editor.tile.button.wizard.hints.${k}`) }}</small>
          </button>
        </div>
        <small class="wiz-group">{{ t("editor.tile.button.wizard.on_screen") }}</small>
        <div class="wiz-cards">
          <button v-for="k in SCREEN" :key="k" type="button" class="wiz-card small" :class="`wiz-kind-${k}`" @click="pickKind(k)">
            <Icon :name="ICONS[k]" /><b>{{ t(`editor.tile.button.kinds.${k}`) }}</b>
          </button>
          <button v-if="which === 'hold' && !own" type="button" class="wiz-card small wiz-kind-none" @click="pickKind('none')">
            <Icon name="close" /><b>{{ t("editor.tile.button.kinds.none") }}</b>
          </button>
        </div>
        <button type="button" class="wiz-quiet wiz-kind-custom" @click="pickKind('custom')"><Icon name="hammer-wrench" />{{ t("editor.tile.button.wizard.kinds.custom") }}</button>
      </template>

      <!-- 2 · Which page -->
      <div v-else-if="step === 'page'" class="wiz-list">
        <button v-for="[id, name] in pages" :key="id" type="button" class="wiz-row" :aria-pressed="modelValue?.page === id && !modelValue?.action ? 'true' : 'false'" @click="pickPage(id)">
          <Icon name="view-column-outline" /><span class="wiz-name">{{ name }}</span>
        </button>
      </div>

      <!-- 2 · Which one -->
      <template v-else-if="step === 'entity'">
        <label class="wiz-search"><Icon name="magnify" />
          <input ref="searchInput" v-model="search" type="search" :placeholder="t('editor.tile.button.wizard.search')" :aria-label="t('editor.tile.button.wizard.search')" /></label>
        <div class="wiz-list">
          <template v-for="group in rooms" :key="group.room">
            <small class="wiz-room">{{ group.room }}</small>
            <button v-for="e in group.list" :key="e.id" type="button" class="wiz-row" :aria-pressed="modelValue?.target === e.id ? 'true' : 'false'" @click="pickEntity(e.id)">
              <span class="wiz-name">{{ e.name || e.id }}</span><small v-if="kind === 'device'" class="wiz-sort">{{ domainInfo(e.id)[0] }}</small><Icon name="chevron-right" class="wiz-go" />
            </button>
          </template>
          <p v-if="!rooms.length" class="wiz-empty">{{ t("editor.tile.button.no_entities") }}</p>
        </div>
      </template>

      <!-- 3 · What to do with the device -->
      <template v-else-if="step === 'action' && kind !== 'custom'">
        <small v-if="actions.own === undefined" class="wiz-empty">{{ t("editor.action.asking") }}</small>
        <small v-else-if="actions.own === null" class="warn">{{ t("editor.action.not_answering") }}</small>
        <div v-else-if="!action" class="wiz-list">
          <button v-for="a in actions.own" :key="a.action" type="button" class="wiz-row tall" :aria-pressed="modelValue?.action === a.action && modelValue?.target === entity ? 'true' : 'false'" @click="pickAction(a)">
            <span class="wiz-name">{{ a.name }}</span><small v-if="a.description">{{ a.description }}</small>
          </button>
          <button v-if="actions.more.length && !moreActions" type="button" class="wiz-quiet" @click="moreActions = true"><Icon name="chevron-down" />{{ t("editor.tile.button.wizard.more_actions", { n: actions.more.length }) }}</button>
          <template v-if="moreActions">
            <button v-for="a in actions.more" :key="a.action" type="button" class="wiz-row tall" @click="pickAction(a)">
              <span class="wiz-name">{{ a.name }}</span><small>{{ a.action }}</small>
            </button>
          </template>
        </div>
        <div v-else class="wiz-fields">
          <b class="wiz-action"><Icon name="check" />{{ action.name }}</b>
          <div v-for="field in shownFields" :key="field.key" class="wiz-field">
            <span class="wiz-label">{{ field.name }}
              <button v-if="!field.required" type="button" class="wiz-icon tiny" :aria-label="t('editor.common.remove')" @click="dropField(field)"><Icon name="close" /></button></span>
            <UiSegmented v-if="selectorOf(field) === 'boolean'" :model-value="String(data[field.key] ?? false)" :label="field.name"
              :segments="[{ value: 'true', label: t('editor.action.on') }, { value: 'false', label: t('editor.action.off') }]" @update:model-value="(v) => setField(field.key, v === 'true')" />
            <span v-else-if="selectorOf(field) === 'constant'" class="wiz-constant">{{ configOf(field).label ?? String(configOf(field).value) }}</span>
            <UiSelect v-else-if="choicesOf(field)" :model-value="String(data[field.key] ?? '')" :aria-label="field.name"
              :options="choicesOf(field)!" @update:model-value="(v) => setField(field.key, v || undefined)" />
            <UiSelect v-else-if="selectorOf(field) === 'entity'" :model-value="String((Array.isArray(data[field.key]) ? (data[field.key] as string[])[0] : data[field.key]) ?? '')" :aria-label="field.name"
              :options="entitiesFor(field)" @update:model-value="(v) => setField(field.key, !v ? undefined : configOf(field).multiple ? [v] : v)" />
            <span v-else-if="selectorOf(field) === 'color_rgb'" class="wiz-inline"><input type="color" :value="toHex(data[field.key])" :aria-label="field.name"
              @input="setField(field.key, [1, 3, 5].map((i) => parseInt(($event.target as HTMLInputElement).value.slice(i, i + 2), 16)))" /></span>
            <span v-else-if="rangeOf(field)" class="wiz-inline">
              <input type="range" :min="rangeOf(field)!.min" :max="rangeOf(field)!.max" :step="rangeOf(field)!.step"
                :value="Number(data[field.key] ?? rangeOf(field)!.min)" :aria-label="field.name" @input="setField(field.key, Number(($event.target as HTMLInputElement).value))" />
              <output>{{ data[field.key] ?? "–" }}{{ rangeOf(field)!.unit ? ` ${rangeOf(field)!.unit}` : "" }}</output>
            </span>
            <span v-else-if="selectorOf(field) === 'number'" class="wiz-inline">
              <input type="number" :value="data[field.key] ?? ''" :aria-label="field.name" :min="configOf(field).min" :max="configOf(field).max"
                :step="configOf(field).step === 'any' ? 'any' : configOf(field).step" :placeholder="field.default === undefined ? '' : String(field.default)"
                @input="setField(field.key, ($event.target as HTMLInputElement).value === '' ? undefined : Number(($event.target as HTMLInputElement).value))" />
              <output v-if="configOf(field).unit_of_measurement">{{ configOf(field).unit_of_measurement }}</output>
            </span>
            <textarea v-else-if="selectorOf(field) === 'text' && configOf(field).multiline" rows="3" :value="textOf(data[field.key])" :aria-label="field.name"
              :placeholder="String(field.default ?? field.example ?? '')" @input="onText(field, ($event.target as HTMLTextAreaElement).value)"></textarea>
            <input v-else type="text" :value="textOf(data[field.key])" :aria-label="field.name"
              :placeholder="String(field.default ?? field.example ?? '')" @input="onText(field, ($event.target as HTMLInputElement).value)" />
            <small v-if="field.description" class="wiz-help">{{ field.description }}</small>
          </div>
          <div v-if="hiddenFields.length || foldedSections.length" class="wiz-chips">
            <small>{{ t("editor.tile.button.wizard.add_value") }}</small>
            <button v-for="field in hiddenFields" :key="field.key" type="button" class="wiz-chip" :title="field.description" @click="addField(field)"><Icon name="plus" />{{ field.name }}</button>
            <button v-for="[section, n] in foldedSections" :key="section" type="button" class="wiz-quiet wiz-more-values" @click="opened = [...opened, section]">
              <Icon name="chevron-down" />{{ section }} ({{ n }})</button>
          </div>
          <small v-if="missing.length" class="warn">{{ t("editor.action.needs", { fields: missing.map((f) => f.name).join(", ") }) }}</small>
          <button type="button" class="btn primary wiz-next" :disabled="missing.length > 0" @click="confirmAction">{{ t("editor.tile.button.wizard.next") }}</button>
        </div>
      </template>

      <!-- 3 · Anything else -->
      <div v-else-if="step === 'action'" class="wiz-fields">
        <small class="wiz-help">{{ t("editor.tile.button.wizard.custom_hint") }}</small>
        <label class="wiz-field"><span class="wiz-label">{{ t("editor.tile.button.action") }}</span>
          <input v-model="advanced.action" class="mono wiz-custom-action" placeholder="light.turn_on" spellcheck="false" /></label>
        <label class="wiz-field"><span class="wiz-label">{{ t("editor.tile.button.data") }}</span>
          <textarea v-model="advanced.data" class="mono" rows="3" spellcheck="false" :placeholder="t('editor.tile.button.data_placeholder')"></textarea></label>
        <small v-if="wrong" class="warn">{{ t("editor.tile.button.wizard.custom_wrong") }}</small>
        <button type="button" class="btn primary wiz-next" @click="confirmAdvanced">{{ t("editor.tile.button.wizard.next") }}</button>
      </div>

      <!-- 4 · And then -->
      <div v-else-if="step === 'then'" class="wiz-list">
        <button type="button" class="wiz-row wiz-stay" :aria-pressed="!modelValue?.page" @click="finish()"><Icon name="check" :class="{ 'wiz-off': modelValue?.page }" /><span class="wiz-name">{{ t("editor.tile.button.stay") }}</span></button>
        <small class="wiz-room">{{ t("editor.tile.button.wizard.then_go") }}</small>
        <button v-for="[id, name] in pages" :key="id" type="button" class="wiz-row" :aria-pressed="modelValue?.page === id" @click="finish(id)"><Icon :name="modelValue?.page === id ? 'check' : 'view-column-outline'" /><span class="wiz-name">{{ name }}</span></button>
      </div>
    </div>
  </div>
</template>

<style scoped>
.wiz { display: grid; min-width: 0; }
.wiz-summary { display: flex; align-items: center; gap: 10px; width: 100%; padding: 8px 10px; border: 1px solid var(--line, rgba(0, 0, 0, 0.12)); border-radius: 10px;
  background: var(--surface, #fff); text-align: left; cursor: pointer; font: inherit; color: inherit; }
.wiz-summary:hover { border-color: var(--accent); }
.wiz-badge { display: grid; place-items: center; width: 32px; height: 32px; flex: none; border-radius: 9px; background: var(--accent-soft, rgba(33, 150, 243, 0.12)); color: var(--accent); }
.wiz-says { display: grid; flex: 1; min-width: 0; gap: 1px; }
.wiz-says b { font-size: 13px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.wiz-says small { font-size: 12px; color: var(--muted); overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.wiz-says .wiz-then { color: var(--accent); }
.wiz-change { flex: none; font-size: 12px; font-weight: 600; color: var(--accent); }
.wiz-panel { display: grid; gap: 8px; padding: 10px; border: 1.5px solid var(--accent); border-radius: 12px; background: var(--surface, #fff); }
.wiz-head { display: flex; align-items: center; gap: 6px; min-width: 0; }
.wiz-title { flex: 1; min-width: 0; font-size: 13px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.wiz-icon { display: grid; place-items: center; width: 26px; height: 26px; flex: none; border: 0; border-radius: 7px; background: transparent; color: var(--muted); cursor: pointer; padding: 0; }
.wiz-icon:hover { background: var(--hover, rgba(0, 0, 0, 0.06)); color: inherit; }
.wiz-icon.tiny { width: 18px; height: 18px; }
.wiz-dots { display: flex; gap: 4px; }
.wiz-dots i { width: 6px; height: 6px; border-radius: 50%; background: var(--line, rgba(0, 0, 0, 0.15)); }
.wiz-dots i.on { background: var(--accent); }
.wiz-group { font-size: 11px; font-weight: 600; letter-spacing: .03em; text-transform: uppercase; color: var(--muted); margin-top: 2px; }
.wiz-cards { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 6px; }
.wiz-card { display: grid; grid-template-columns: auto minmax(0, 1fr); column-gap: 8px; row-gap: 1px; align-items: center; padding: 8px 9px; text-align: left;
  border: 1px solid var(--line, rgba(0, 0, 0, 0.12)); border-radius: 10px; background: var(--surface, #fff); cursor: pointer; font: inherit; color: inherit; }
.wiz-card:hover { border-color: var(--accent); background: var(--accent-soft, rgba(33, 150, 243, 0.06)); }
.wiz-card > :first-child { grid-row: span 2; color: var(--accent); }
.wiz-cards.one { grid-template-columns: minmax(0, 1fr); gap: 4px; }
.wiz-cards.one .wiz-card { column-gap: 10px; padding: 7px 9px; }
.wiz-ico { display: grid; place-items: center; width: 30px; height: 30px; border-radius: 8px; background: var(--accent-soft, rgba(33, 150, 243, 0.12)); }
.wiz-card b { font-size: 12.5px; line-height: 1.2; }
.wiz-card small { font-size: 11px; line-height: 1.25; color: var(--muted); }
.wiz-card.small > :first-child { grid-row: auto; }
.wiz-quiet { display: flex; align-items: center; gap: 6px; justify-self: start; border: 0; background: transparent; color: var(--muted); font: inherit; font-size: 12px; cursor: pointer; padding: 4px 2px; }
.wiz-quiet:hover { color: var(--accent); }
.wiz-search { display: flex; align-items: center; gap: 6px; height: 34px; padding: 0 10px; border: 1px solid var(--line, rgba(0, 0, 0, 0.14)); border-radius: 9px; color: var(--muted); }
.wiz-search:focus-within { border-color: var(--accent); }
.wiz-search input { flex: 1; min-width: 0; border: 0; outline: 0; background: transparent; font-size: 13px; color: var(--text, inherit); padding: 0; }
.wiz-list { display: grid; grid-template-columns: minmax(0, 1fr); gap: 1px; max-height: 320px; overflow: auto; margin: 0 -4px; padding: 0 4px; }
.wiz-room { position: sticky; top: 0; z-index: 1; font-size: 11px; font-weight: 600; color: var(--muted); padding: 7px 6px 3px; background: var(--surface, #fff); }
.wiz-row { display: flex; align-items: center; gap: 8px; width: 100%; padding: 7px 8px; border: 0; border-radius: 8px; background: transparent; text-align: left; cursor: pointer; font: inherit; font-size: 13px; color: inherit; }
.wiz-row:hover { background: var(--hover, rgba(0, 0, 0, 0.05)); }
.wiz-row[aria-pressed="true"] { background: var(--accent-soft, rgba(33, 150, 243, 0.12)); }
.wiz-off { visibility: hidden; }
.wiz-row.tall { flex-direction: column; align-items: stretch; gap: 1px; }
.wiz-row small { font-size: 11px; line-height: 1.3; color: var(--muted); }
.wiz-name { flex: 1; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.wiz-go { color: var(--muted); opacity: .5; }
.wiz-sort { flex: none; font-size: 11px; color: var(--muted); }
.wiz-empty { padding: 8px 6px; margin: 0; font-size: 12px; color: var(--muted); }
.wiz-fields { display: grid; gap: 10px; }
.wiz-action { display: flex; align-items: center; gap: 6px; font-size: 13px; }
.wiz-action > :first-child { color: var(--accent); }
.wiz-field { display: grid; gap: 4px; min-width: 0; }
.wiz-label { display: flex; align-items: center; justify-content: space-between; font-size: 12px; font-weight: 600; }
.wiz-field input:not([type="range"]):not([type="color"]), .wiz-field textarea { width: 100%; padding: 6px 8px; font-size: 13px; border-radius: 7px; }
.wiz-help { font-size: 11.5px; line-height: 1.35; color: var(--muted); }
.wiz-inline { display: flex; align-items: center; gap: 10px; }
.wiz-inline input[type="range"] { flex: 1; min-width: 0; accent-color: var(--accent); }
.wiz-constant { font-size: 12.5px; color: var(--muted); }
.wiz-inline output { min-width: 46px; text-align: right; font-size: 12.5px; font-variant-numeric: tabular-nums; }
.wiz-chips { display: flex; flex-wrap: wrap; align-items: center; gap: 5px; }
.wiz-chips small { width: 100%; font-size: 11px; color: var(--muted); }
.wiz-chip { display: inline-flex; align-items: center; gap: 3px; padding: 3px 9px 3px 6px; border: 1px solid var(--line, rgba(0, 0, 0, 0.14)); border-radius: 99px;
  background: transparent; font: inherit; font-size: 12px; color: inherit; cursor: pointer; }
.wiz-chip:hover { border-color: var(--accent); color: var(--accent); }
.wiz-next { justify-self: end; }
.mono { font-family: ui-monospace, monospace; }
</style>
