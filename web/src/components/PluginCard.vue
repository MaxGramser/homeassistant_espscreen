<script setup lang="ts">
// One plugin as a card: its picture, its name and maker, one line of what it does, and what others think of it. The
// Plugins page and a screen's Plugins tab draw the same card; only the state they hand it differs. Where a plugin can go
// on a screen the card has Add; where it is on one already, or does not fit, the same corner says that. `why` is the
// reason the store shows it ("Works with ..."), above what it does. The card itself opens the details.
import { computed } from "vue";
import { editorNumber, t } from "../i18n";
import { text, type Plugin } from "../model/plugins";
import { glyph } from "../model/topbar";
import PluginAdd from "./plugins/PluginAdd.vue";
import PluginCover from "./plugins/PluginCover.vue";
import Icon from "./ui/Icon.vue";
import { usePluginsStore, type Status } from "../stores/plugins";
import { useUiStore } from "../stores/ui";

const plugins = usePluginsStore();
const ui = useUiStore();

// Without `staged` the card has no Add: Vue makes a boolean that is left out false, which would show a key that does nothing.
const props = withDefaults(defineProps<{ plugin: Plugin; status: Status; chosen: boolean; staged?: boolean | null; why?: string }>(), { staged: null, why: "" });
const emit = defineEmits<{ open: []; add: [] }>();
const label = computed(() => plugins.labelOf(props.plugin));
const stage = computed(() => plugins.stageOf(props.plugin));
// A heart on the card: once this app said yes to a public count it goes at once, else the details open and ask.
async function heart() {
  if (!props.plugin.liked && !plugins.likeConsent) { plugins.likeAsk = props.plugin.id; emit("open"); return; }
  try { await plugins.like(props.plugin, !props.plugin.liked); } catch (error: any) { ui.toast(error.message); }
}
</script>

<template>
  <div role="listitem" tabindex="0" class="plugin-card" :class="[status.kind, { chosen, staged}]" :data-plugin="plugin.id"
    @click="$emit('open')" @keydown.enter.self="$emit('open')">
    <PluginCover :plugin="plugin" />
    <span class="plugin-icon" :class="{ tessera: plugin.tessera }" aria-hidden="true"><span class="mdi">{{ glyph(plugin.icon) }}</span></span>
    <span class="plugin-words">
      <b>{{ text(plugin.name) }}</b>
      <small>{{ plugin.tessera ? t("editor.plugins.from_tessera") : t("editor.plugins.by", { maker: plugin.maintainer }) }}<template v-if="stage"> · <span :title="t(`editor.plugins.stage_hint.${stage}`)">{{ t(`editor.plugins.stage.${stage}`) }}</span></template></small>
    </span>
    <span class="plugin-summary"><em v-if="why" class="plugin-why">{{ why }}</em>{{ text(plugin.summary) }}</span>
    <span class="plugin-foot">
      <span v-if="plugin.rating != null" class="plugin-numbers" :title="t('editor.plugins.numbers.rating', { rating: editorNumber(plugin.rating.toFixed(1)), n: plugin.ratings || 0 }, plugin.ratings || 0)">
        <Icon name="star" class="star" />{{ editorNumber(plugin.rating.toFixed(1)) }}</span>
      <span v-if="plugin.homes" class="plugin-numbers" :title="t('editor.plugins.numbers.homes', { n: plugin.homes }, plugin.homes)">
        <Icon name="home-outline" />{{ plugin.homes }}</span>
      <!-- A heart right on the card, for any plugin of the index: the first one opens the details, which ask once. -->
      <button v-if="plugin.source === 'index'" type="button" class="plugin-likes" :class="{ mine: plugin.liked }" :aria-pressed="Boolean(plugin.liked)"
        :title="plugin.likes ? t('editor.plugins.likes.count', { n: plugin.likes }, plugin.likes) : t('editor.plugins.likes.like_hint')"
        :aria-label="t(plugin.liked ? 'editor.plugins.likes.unlike' : 'editor.plugins.likes.like')" @click.stop="heart">
        <Icon :name="plugin.liked ? 'heart' : 'heart-outline'" /><template v-if="plugin.likes">{{ plugin.likes }}</template></button>
      <em v-if="label === 'test'" class="plugin-chip test">{{ t("editor.plugins.label.test") }}</em>
      <PluginAdd v-if="staged != null" :staged="staged" :name="text(plugin.name)" @add="$emit('add')" />
      <span v-else-if="status.label" class="plugin-state" :class="status.kind">
        <Icon v-if="status.kind === 'installed'" name="check" />
        <Icon v-else-if="status.kind === 'update'" name="update" />
        <Icon v-else-if="status.kind === 'missing'" name="alert-circle-outline" />
        <Icon v-else-if="status.kind === 'elsewhere'" name="information-outline" />
        <span v-else-if="status.kind === 'building'" class="spin" aria-hidden="true"></span>
        {{ status.label }}
      </span>
    </span>
  </div>
</template>
