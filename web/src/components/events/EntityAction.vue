<script setup lang="ts">
// One of Home Assistant's own actions for an entity the person picks, as an alert's button and the doorbell's door key do
// it (AlertButton, DoorStep): the entity, then the actions Home Assistant offers for it (entity-actions, as a tile's
// Perform action lists them), the first of them until another is chosen.
import { computed, watch } from "vue";
import { t } from "../../i18n";
import { useEntitiesStore } from "../../stores/entities";
import { useInventoryStore } from "../../stores/inventory";
import Icon from "../ui/Icon.vue";
import UiPicker from "../ui/UiPicker.vue";

type Choice = { entity: string; action: string };
// `empty`: what the key says while no entity is picked. `clearable`: a cross takes the entity away again, with `empty` as
// its name. `without`: domains someone picks elsewhere.
const props = withDefaults(defineProps<{ id: string; entity?: string; action?: string; empty: string; clearable?: boolean; without?: readonly string[] }>(), { entity: "", action: "", without: () => [] });
const emit = defineEmits<{ pick: [value: Partial<Choice>] }>();
const inv = useInventoryStore();
const entities = useEntitiesStore();

// Entities that only report have nothing to do; everything else is offered.
const READ_ONLY = ["sensor", "binary_sensor", "event", "camera", "image", "zone", "sun", "person", "device_tracker", "weather", "calendar"];
const domainOf = (id: string) => id.split(".", 1)[0];
const all = computed(() => inv.inventory.entities || []);
const items = computed(() => all.value.filter((e) => ![...READ_ONLY, ...props.without].includes(domainOf(e.id)))
  .map((e) => ({ id: e.id, name: e.name || e.id, hint: [e.area, e.id].filter(Boolean).join(" · ") })));
const name = computed(() => all.value.find((e) => e.id === props.entity)?.name || props.entity);
// The entity's own actions that need nothing but the entity (Home Assistant's generic ones and those asking for more left out).
const actions = computed(() => (props.entity ? entities.entityActions[props.entity] || [] : [])
  .filter((a) => a.action.startsWith(`${domainOf(props.entity)}.`) && !a.fields.some((f) => f.required)));
watch(() => props.entity, (entity) => { if (entity) entities.loadEntityActions(entity); }, { immediate: true });
watch(actions, (list) => { if (list.length && !list.some((a) => a.action === props.action)) emit("pick", { action: list[0].action }); });
</script>

<template>
  <div class="picked">
    <UiPicker :id="id" :items="items" :placeholder="t('editor.plugin_tile.search')" :empty="t('editor.events.wizard.none')" width="var(--reka-popover-trigger-width)"
      @pick="(entity: string) => emit('pick', { entity, action: '' })">
      <template #trigger><button type="button" class="ghost-btn wide-pick"><Icon name="magnify" />{{ entity ? name : empty }}</button></template>
    </UiPicker>
    <button v-if="clearable && entity" type="button" class="btn quiet mini" :title="empty" @click="emit('pick', { entity: '', action: '' })"><Icon name="close" /></button>
  </div>
  <div v-if="actions.length" class="actions" role="radiogroup">
    <button v-for="a in actions" :key="a.action" type="button" class="action-chip" role="radio" :aria-checked="action === a.action ? 'true' : 'false'" :title="a.description" @click="emit('pick', { action: a.action })">{{ a.name }}</button>
  </div>
  <small v-else-if="entity && entities.entityActions[entity]" class="hint">{{ t("editor.alerts.wizard.buttons.no_actions") }}</small>
</template>

<style scoped>
.picked { display: flex; align-items: center; gap: 8px; }
.wide-pick { flex: 1; justify-content: flex-start; }
.actions { display: flex; flex-wrap: wrap; gap: 6px; }
.action-chip { border: 1px solid var(--line); background: var(--surface); color: var(--ink); border-radius: 999px; padding: 5px 11px; font: inherit; font-size: 12.5px; cursor: pointer; }
.action-chip[aria-checked="true"] { border-color: var(--accent); background: var(--accent-soft); color: var(--accent); }
</style>
