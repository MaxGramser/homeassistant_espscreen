<script setup lang="ts">
// A choice that is on or off in a menu (Reka UI's checkbox item): a tick, what it is, and on the right a short hint (a
// count). Choosing it leaves the menu open, so several can be chosen in a row. With `icon` it is a setting that is on or
// off: its sign on the left and a switch on the right, which also shows that it is off.
import { DropdownMenuCheckboxItem, DropdownMenuItemIndicator } from "reka-ui";
import type { IconName } from "../../model/ui-icons";
import Icon from "./Icon.vue";
defineProps<{ hint?: string; icon?: IconName; disabled?: boolean }>();
const on = defineModel<boolean>({ default: false });
</script>

<template>
  <DropdownMenuCheckboxItem v-model="on" class="ui-menu-item" :class="{ 'ui-menu-check': !icon }" :disabled="disabled" @select="(e: Event) => e.preventDefault()">
    <Icon v-if="icon" class="ui-menu-icon" :name="icon" />
    <span v-else class="ui-menu-tick"><DropdownMenuItemIndicator><Icon name="check" /></DropdownMenuItemIndicator></span>
    <span class="ui-menu-text"><slot /></span>
    <small v-if="hint" class="ui-menu-end">{{ hint }}</small>
    <span v-if="icon" class="ui-switch" :data-state="on ? 'checked' : 'unchecked'" aria-hidden="true"><span class="ui-switch-thumb" /></span>
  </DropdownMenuCheckboxItem>
</template>
