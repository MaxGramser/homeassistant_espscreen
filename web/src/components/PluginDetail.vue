<script setup lang="ts">
// The details of one plugin, in a window over the store (plugins/PluginWindow.vue): who made it, then two columns. Beside
// stands what to do with it, what it may do and the room it takes, in sight all the while; the rest is what it looks like
// and does, its README and what it adds. On the Plugins page (no `screen`) the action is a box per screen, ticked where it
// is on and greyed out with its reason where it does not fit (plugins/PluginOnScreens); in a screen's Plugins tab it is
// the one action for that screen (plugins/PluginOnScreen). Taking it off is said here, once, for either.
import { computed, ref, watch } from "vue";
import { editorLanguage, editorNumber, t, te } from "../i18n";
import { changesBetween, flashShare, inEditorLanguage, text, type Plugin } from "../model/plugins";
import { glyph } from "../model/topbar";
import type { Screen } from "../types";
import PluginReadme from "./PluginReadme.vue";
import PluginSettings from "./PluginSettings.vue";
import PluginSetup from "./PluginSetup.vue";
import StarPicker from "./StarPicker.vue";
import PluginOnScreen from "./plugins/PluginOnScreen.vue";
import PluginOnScreens from "./plugins/PluginOnScreens.vue";
import PluginRights from "./plugins/PluginRights.vue";
import PluginShots from "./plugins/PluginShots.vue";
import Icon from "./ui/Icon.vue";
import { useUiStore } from "../stores/ui";
import { usePluginsStore } from "../stores/plugins";

const ui = useUiStore();
const plugins = usePluginsStore();

const props = defineProps<{ plugin: Plugin; screen?: Screen | null }>();
const emit = defineEmits<{ close: [] }>();

const label = computed(() => plugins.labelOf(props.plugin));
const stage = computed(() => plugins.stageOf(props.plugin));
const kb = (value: number) => editorNumber(value);
const percent = (share: number) => `${editorNumber((share * 100).toFixed(1))} %`;
const works = computed(() => props.plugin.boards === "any"
  ? t(props.plugin.requires.psram ? "editor.plugins.works.any_psram" : "editor.plugins.works.any")
  : (props.plugin.board_names || props.plugin.boards).join(", "));
const domainName = (domain: string) => (te(`editor.domains.${domain}`) ? t(`editor.domains.${domain}`) : domain);
// A plugin whose own words are not in the editor's language shows them in English and says so, once.
const englishOnly = computed(() => !editorLanguage().startsWith("en") && !inEditorLanguage(props.plugin.readme));

// ---- One screen (its Plugins tab) ----
const here = computed(() => props.screen || null);
const hereStatus = computed(() => (here.value ? plugins.statusOn(props.plugin, here.value) : null));
const hereInstalled = computed(() => (here.value ? plugins.installedOn(here.value, props.plugin.id) : undefined));
const hereFlash = computed(() => (here.value ? flashShare(props.plugin, here.value, plugins.partsKb(here.value, props.plugin)) : null));
// The settings of a plugin this screen runs, grouped by what a change does: at once (its ESPHome entities), for every
// screen (what was filled in once), or a new build of this screen (its own inputs and parts).
const sharedInputs = computed(() => (props.plugin.inputs || []).filter((input) => input.scope === "all"));
const buildInputs = computed(() => (props.plugin.inputs || []).filter((input) => input.scope === "screen").length + (props.plugin.parts || []).length);
const hereSettings = computed(() => Boolean(here.value && hereInstalled.value
  && (props.plugin.settings?.length || sharedInputs.value.length || buildInputs.value)));
const hereChanged = computed(() => Boolean(here.value && plugins.setupChanged(here.value, props.plugin)));

// ---- What it needs and what it brings ----
const byId = (id: string) => plugins.index.find((p) => p.id === id);
const nameOf = (id: string) => (byId(id) ? text(byId(id)!.name) : id);
const feature = (name: string) => (te(`editor.plugins.features.${name}`) ? t(`editor.plugins.features.${name}`) : name);
// Taking it off: a plugin that needs it goes with it, and one that only came along with it may go too; the person says.
// It is set aside in the tray, as adding is, so a screen builds once with all of its changes.
const confirming = ref<null | { screens: Screen[]; with: string[]; orphans: string[] }>(null);
const alsoOrphans = ref(true);
function askRemove(screens: Screen[]) {
  const plan = plugins.removalPlan(screens, props.plugin);
  if (!plan.with.length && !plan.orphans.length) return plugins.setAsideRemoval(screens, props.plugin);
  alsoOrphans.value = true;
  confirming.value = { screens, ...plan };
}
function confirmRemove() {
  const ask = confirming.value!;
  confirming.value = null;
  plugins.setAsideRemoval(ask.screens, props.plugin, [...ask.with, ...(alsoOrphans.value ? ask.orphans : [])]);
}
// A plugin added with a link, or a folder someone was making, that no screen runs, is taken off the list again.
async function forget() {
  try { await plugins.forgetLink(props.plugin); emit("close"); } catch (error: any) { ui.toast(error.message); }
}
// A like, for any plugin of the index: the first one asks once whether it may count in a public number (plugin_likes.py).
// A heart on a card in the list that had not asked yet opens these details with the question (likeAsk).
const askingLike = ref(false);
async function toggleLike(consent = false) {
  if (!props.plugin.liked && !plugins.likeConsent && !consent) { askingLike.value = true; return; }
  askingLike.value = false;
  try { await plugins.like(props.plugin, !props.plugin.liked, consent); } catch (error: any) { ui.toast(error.message); }
}
watch(() => [plugins.likeAsk, props.plugin.id], () => {
  if (plugins.likeAsk && plugins.likeAsk === props.plugin.id) { plugins.likeAsk = null; askingLike.value = true; }
}, { immediate: true });
// Stars, for a plugin one of the screens runs; changed or taken back here at any time. On a screen's Plugins tab the
// rating goes with that screen's model.
const rating = ref(false);
async function rate(stars: number | null) {
  rating.value = true;
  try { await plugins.rate(props.plugin, stars, here.value?.id); } catch (error: any) { ui.toast(error.message); }
  finally { rating.value = false; }
}
const numbers = computed(() => [
  props.plugin.rating != null ? t("editor.plugins.numbers.rating", { rating: editorNumber(props.plugin.rating.toFixed(1)), n: props.plugin.ratings || 0 }, props.plugin.ratings || 0)
    : props.plugin.ratings ? t("editor.plugins.numbers.few", { n: props.plugin.ratings }, props.plugin.ratings) : "",
  props.plugin.homes ? t("editor.plugins.numbers.homes", { n: props.plugin.homes }, props.plugin.homes) : "",
].filter(Boolean).join(" · "));

// Its README without the title, which is the plugin's name once more; a long one folds after its first lines, so what the
// plugin adds and may do is not a long way down.
const README_FOLDS = 1600;
const readme = computed(() => text(props.plugin.readme).replace(/^\s*#\s[^\n]*\n+/, "").trim());
const readmeOpen = ref(false);
const readmeFolded = computed(() => !readmeOpen.value && readme.value.length > README_FOLDS);

// Its picture for the Plugins page (store.png), large above its name; one the add-on cannot serve folds away.
const failedPicture = ref<string | null>(null);

// What an update brings: the plugin's changelog from the version the screen runs (on the Plugins page: the oldest of the
// screens with the update) up to the one on offer, and GitHub's compare as the full story. Every release, folded, for a
// plugin with a changelog and no update waiting.
const newsFrom = computed(() => plugins.newsFrom(props.plugin, here.value));
const news = computed(() => (newsFrom.value ? changesBetween(text(props.plugin.changelog || {}), newsFrom.value, props.plugin.version) : ""));
// Several versions behind, the news is as long as a README: its first lines stand here too, above the pictures.
const NEWS_FOLDS = 700;
const newsOpen = ref(false);
const newsFolded = computed(() => !newsOpen.value && news.value.length > NEWS_FOLDS);
const newsCompare = computed(() => plugins.compareFor(props.plugin, here.value));
const history = computed(() => (!newsFrom.value ? changesBetween(text(props.plugin.changelog || {})) : ""));
</script>

<template>
  <div class="pd-top">
    <span class="plugin-icon large" :class="{ tessera: plugin.tessera }" aria-hidden="true"><span class="mdi">{{ glyph(plugin.icon) }}</span></span>
    <div class="pd-title">
      <h2 id="plugin-name">{{ text(plugin.name) }}</h2>
      <p class="pd-by">{{ plugin.tessera ? t("editor.plugins.from_tessera") : t("editor.plugins.by", { maker: plugin.maintainer }) }}</p>
    </div>
    <span class="pd-top-end">
      <!-- A heart for any plugin of the index, also one no screen runs: "great that you made this". -->
      <button v-if="plugin.source === 'index'" type="button" class="pd-like" id="plugin-like" :class="{ on: plugin.liked }" :aria-pressed="Boolean(plugin.liked)"
        :title="t(plugin.liked ? 'editor.plugins.likes.unlike' : 'editor.plugins.likes.like_hint')"
        @click="toggleLike()"><Icon :name="plugin.liked ? 'heart' : 'heart-outline'" /><span>{{ plugin.likes || 0 }}</span></button>
    </span>
  </div>
  <div v-if="askingLike" class="pd-confirm" id="plugin-like-ask">
    <p>{{ t("editor.plugins.likes.ask") }} <a href="https://tessera-maxgramser.on-forge.com/privacy" target="_blank" rel="noopener">{{ t("editor.plugins.privacy") }}</a></p>
    <div class="pd-buttons">
      <button type="button" class="btn primary" id="plugin-like-yes" @click="toggleLike(true)"><Icon name="heart" />{{ t("editor.plugins.likes.like") }}</button>
      <button type="button" class="btn quiet" @click="askingLike = false">{{ t("editor.common.cancel") }}</button>
    </div>
  </div>
  <p v-if="numbers" class="pd-numbers" id="plugin-numbers"><Icon v-if="plugin.rating != null" name="star" class="pd-star" />{{ numbers }}</p>

  <div class="pd-columns">
    <div class="pd-side">
      <!-- Taking it off when another plugin needs it, or one only came along with it: said once, decided here. -->
      <div v-if="confirming" class="pd-confirm" id="plugin-remove-ask">
        <p v-if="confirming.with.length">{{ t("editor.plugins.remove_ask.needed", { names: confirming.with.map(nameOf).join(", "), name: text(plugin.name) }) }}</p>
        <label v-if="confirming.orphans.length" class="pd-part">
          <input type="checkbox" v-model="alsoOrphans" id="plugin-remove-orphans" />
          <span><b>{{ t("editor.plugins.remove_ask.orphans", { names: confirming.orphans.map(nameOf).join(", ") }) }}</b><small>{{ t("editor.plugins.remove_ask.orphans_note", { name: text(plugin.name) }) }}</small></span>
        </label>
        <div class="pd-buttons">
          <button type="button" class="btn primary" id="plugin-remove-yes" @click="confirmRemove">{{ confirming.with.length ? t("editor.plugins.remove_ask.both") : t("editor.plugins.remove_ask.go") }}</button>
          <button type="button" class="btn quiet" @click="confirming = null">{{ t("editor.common.cancel") }}</button>
        </div>
      </div>

      <!-- In a screen's tab: the action for this screen; on the Plugins page: a box per screen. -->
      <PluginOnScreen v-if="here" :plugin="plugin" :screen="here" @remove="askRemove" />
      <PluginOnScreens v-else :plugin="plugin" @remove="askRemove" />
      <div v-if="plugins.canRate(plugin)" class="pd-rate" id="plugin-rate">
        <span class="pd-rate-label">{{ plugin.stars ? t("editor.plugins.stars.yours") : t("editor.plugins.stars.give") }}</span>
        <StarPicker :model-value="plugin.stars ?? null" :label="t('editor.plugins.stars.label', { name: text(plugin.name) })" :disabled="rating" small id="plugin-rate-stars" @update:model-value="rate" />
        <button v-if="plugin.stars" type="button" class="btn link pd-rate-clear" id="plugin-rate-clear" :disabled="rating" @click="rate(null)">{{ t("editor.plugins.stars.clear") }}</button>
      </div>
      <div class="pd-facts">
      <PluginRights :plugin="plugin" />

      <section v-if="label !== 'test'" class="pd-section">
        <h3>{{ here ? t("editor.plugins.room.title", { screen: here.name }) : t("editor.plugins.room.title_all") }}</h3>
        <template v-if="hereFlash">
          <div class="pd-meter" :class="{ tight: hereFlash.after > 0.9 }" role="meter" aria-valuemin="0" aria-valuemax="100" :aria-valuenow="Math.round(hereFlash.after * 100)">
            <i class="before" :style="{ width: hereFlash.before * 100 + '%' }"></i>
            <i class="added" :style="{ left: hereFlash.before * 100 + '%', width: Math.max(0.6, (hereFlash.after - hereFlash.before) * 100) + '%' }"></i>
          </div>
          <p class="pd-room">{{ t("editor.plugins.room.small", { kb: kb(plugin.flash_kb + (here ? plugins.partsKb(here, plugin) : 0)), before: percent(hereFlash.before), after: percent(hereFlash.after) }) }}</p>
        </template>
        <p v-else-if="here" class="pd-room">{{ t("editor.plugins.room.large", { kb: kb(plugin.flash_kb + plugins.partsKb(here, plugin)) }) }}</p>
        <p v-else class="pd-room">{{ t("editor.plugins.room.per_screen", { kb: kb(plugin.flash_kb) }) }}</p>
        <p class="pd-room"><span class="pd-works">{{ t("editor.plugins.works.title") }}</span> {{ works }}</p>
        <p class="pd-room pd-works">{{ [t("editor.plugins.version", { version: plugin.version }), plugin.license].filter(Boolean).join(" · ") }}</p>
      </section>

      <section v-if="plugins.forgettable(plugin)" class="pd-section" id="plugin-forget">
        <p class="pd-note">{{ plugin.source === "folder" ? t("editor.plugins.forget.note_folder", { id: plugin.id }) : t("editor.plugins.forget.note") }}</p>
        <button type="button" class="btn" id="plugin-forget-go" @click="forget"><Icon name="delete-outline" />{{ t("editor.plugins.forget.go") }}</button>
      </section>
      <p class="pd-links">
        <a v-if="plugin.repo" :href="plugin.repo" target="_blank" rel="noopener">{{ t("editor.plugins.source_code") }}</a>
        <a v-if="plugin.repo && !plugin.tessera" :href="`${plugin.repo}/issues`" target="_blank" rel="noopener">{{ t("editor.plugins.issues") }}</a>
        <a v-if="plugin.privacy" :href="plugin.privacy" target="_blank" rel="noopener">{{ t("editor.plugins.privacy") }}</a>
      </p>
      </div>
    </div>

    <div class="pd-main">
      <!-- What an update brings, before the person presses it: the changelog's lines from the version they run. -->
      <section v-if="newsFrom" class="pd-section pd-news" id="plugin-news">
        <h3>{{ t("editor.plugins.news.title", { version: plugin.version }) }}</h3>
        <div v-if="news" :class="{ 'pd-folded': newsFolded }"><PluginReadme :source="news" :repo="plugin.repo" :plugin="plugin.id" :version="plugin.ref" /></div>
        <p v-else class="pd-room">{{ t("editor.plugins.news.none") }}</p>
        <button v-if="newsFolded" type="button" class="btn link pd-more" id="plugin-news-more" @click="newsOpen = true">{{ t("editor.plugins.readme.more") }}</button>
        <a v-if="newsCompare" class="pd-news-link" :href="newsCompare" target="_blank" rel="noopener">{{ t("editor.plugins.changes") }}</a>
      </section>

      <!-- A plugin this screen runs: all of its settings in one place, in three groups by what a change does. -->
      <section v-if="here && hereSettings" class="pd-section pd-settings" id="plugin-settings">
        <h3>{{ t("editor.plugins.settings.title") }}</h3>
        <div v-if="plugin.settings?.length" class="pd-group" id="plugin-settings-live">
          <p class="pd-group-head"><b>{{ t("editor.plugins.settings.live") }}</b><small>{{ t("editor.plugins.settings.live_note") }}</small></p>
          <PluginSettings :plugin="plugin.id" :expected="plugin.settings" />
        </div>
        <div v-if="sharedInputs.length" class="pd-group" id="plugin-settings-shared">
          <p class="pd-group-head"><b>{{ t("editor.plugins.settings.shared") }}</b><small>{{ t("editor.plugins.settings.shared_note") }}</small></p>
          <PluginSetup :plugin="plugin" :screens="[here]" only="shared" />
        </div>
        <div v-if="buildInputs" class="pd-group" id="plugin-settings-build">
          <p class="pd-group-head"><b>{{ t("editor.plugins.settings.build") }}</b><small>{{ t("editor.plugins.settings.build_note", { screen: here.name }) }}</small></p>
          <PluginSetup :plugin="plugin" :screens="[here]" only="screen" />
        </div>
        <button v-if="sharedInputs.length || buildInputs" type="button" class="btn primary pd-save" id="plugin-settings-save"
          :disabled="!hereChanged || hereStatus?.kind === 'building'" @click="plugins.addPlugin([here], plugin)">{{ t("editor.plugins.settings.save_build") }}</button>
      </section>

      <!-- What it looks like: the screens that run it, or the one picture its maker drew. -->
      <PluginShots :plugin="plugin">
        <img v-if="plugin.image && failedPicture !== plugin.image" class="pd-picture" id="plugin-picture" :src="plugin.image" alt=""
          decoding="async" @error="failedPicture = plugin.image ?? null" />
      </PluginShots>
      <p v-if="text(plugin.summary)" class="pd-description">{{ text(plugin.summary) }}</p>
      <p class="pd-chips">
        <em v-if="label === 'test'" class="plugin-chip test">{{ t("editor.plugins.label.test") }}</em>
        <em v-if="stage" class="plugin-chip" :class="stage" id="plugin-stage">{{ t(`editor.plugins.stage.${stage}`) }}</em>
        <em v-if="plugin.type" class="plugin-chip" id="plugin-type">{{ t(`editor.plugins.types.${plugin.type}`) }}</em>
        <em v-for="name in plugin.topics || []" :key="name" class="plugin-chip topic">{{ t(`editor.plugins.topics.${name}`) }}</em>
        <em v-for="mark in plugin.attributes" :key="mark" class="plugin-chip attribute">{{ t(`editor.plugins.attribute.${mark}`) }}</em>
        <em v-if="englishOnly" class="plugin-chip attribute" id="plugin-english-only">{{ t("editor.plugins.english_only") }}</em>
      </p>
      <p v-if="stage" class="pd-stage" id="plugin-stage-hint">{{ t(`editor.plugins.stage_hint.${stage}`) }}</p>
      <!-- The plugin's README: what to do in Home Assistant, where a key comes from. Its own words, safely shown. -->
      <section v-if="readme" class="pd-section" id="plugin-readme">
        <h3>{{ t("editor.plugins.readme.title") }}</h3>
        <div :class="{ 'pd-folded': readmeFolded }"><PluginReadme :source="readme" :repo="plugin.repo" :plugin="plugin.id" :version="plugin.ref" /></div>
        <button v-if="readmeFolded" type="button" class="btn link pd-more" id="plugin-readme-more" @click="readmeOpen = true">{{ t("editor.plugins.readme.more") }}</button>
      </section>

      <section v-if="label !== 'test'" class="pd-section">
        <h3>{{ t("editor.plugins.adds.title") }}</h3>
        <ul class="pd-list">
          <li v-for="tile in plugin.tiles || []" :key="`tile-${tile.id}`"><Icon name="view-dashboard-outline" /><span><b>{{ t("editor.plugins.adds.tile", { name: text(tile.name) }) }}</b><small>{{ !tile.min ? t("editor.plugins.adds.tile_only_page") : t(tile.full ? "editor.plugins.adds.tile_sizes_or_page" : "editor.plugins.adds.tile_sizes", { min: tile.min, max: tile.max }) }}</small></span></li>
          <li v-for="card in plugin.cards || []" :key="`card-${card.id}`"><Icon name="monitor-eye" /><span><b>{{ t("editor.plugins.adds.card", { name: text(card.name) }) }}</b></span></li>
          <li v-for="action in plugin.tap_actions || []" :key="`tap-${action.id}`"><Icon name="gesture-tap" /><span><b>{{ t("editor.plugins.adds.tap", { name: text(action.label) }) }}</b><small>{{ t("editor.plugins.adds.tap_on", { domains: action.domains.map(domainName).join(", ") }) }}</small></span></li>
          <li v-for="(signal, i) in plugin.signals || []" :key="`signal-${i}`"><Icon name="home-assistant" /><span><b>{{ t(signal.kind === "events" ? "editor.plugins.adds.tells" : "editor.plugins.adds.does", { name: text(signal.label) }) }}</b><small v-if="signal.hint">{{ text(signal.hint) }}</small></span></li>
          <li v-for="bar in plugin.bar_items || []" :key="`bar-${bar.id}`"><Icon name="page-layout-header" /><span><b>{{ t("editor.plugins.adds.bar", { name: text(bar.label) }) }}</b></span></li>
          <li v-if="plugin.settings?.length"><Icon name="cog-outline" /><span><b>{{ t("editor.plugins.adds.settings") }}</b><small>{{ t("editor.plugins.adds.settings_where") }}</small></span></li>
        </ul>
      </section>

      <section v-if="plugin.requires.plugins?.length || plugin.requires.features?.length || plugin.provides?.length" class="pd-section" id="plugin-needs">
        <h3>{{ t("editor.plugins.needs.title") }}</h3>
        <ul class="pd-list">
          <li v-for="id in plugin.requires.plugins || []" :key="`p-${id}`"><Icon name="puzzle-outline" /><span><b>{{ nameOf(id) }}</b><small>{{ t("editor.plugins.needs.plugin") }}</small></span></li>
          <li v-for="name in plugin.requires.features || []" :key="`f-${name}`"><Icon name="speaker" /><span><b>{{ t("editor.plugins.needs.feature", { what: feature(name) }) }}</b><small>{{ t("editor.plugins.needs.feature_note") }}</small></span></li>
          <li v-for="name in plugin.provides || []" :key="`b-${name}`"><Icon name="puzzle-outline" /><span><b>{{ t("editor.plugins.needs.brings", { what: feature(name) }) }}</b><small>{{ t("editor.plugins.needs.brings_note") }}</small></span></li>
        </ul>
      </section>

      <details v-if="history" class="pd-section pd-history" id="plugin-history">
        <summary><h3>{{ t("editor.plugins.news.history") }}</h3><Icon name="chevron-down" /></summary>
        <PluginReadme :source="history" :repo="plugin.repo" :plugin="plugin.id" :version="plugin.ref" />
      </details>
    </div>
  </div>
</template>
