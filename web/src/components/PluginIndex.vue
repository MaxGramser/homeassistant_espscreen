<script setup lang="ts">
// The store of plugins: one bar to find a plugin (the search, a tab per kind, a filter, the order), the shelves to look
// around in, every plugin as a card under them, and folded away what does not fit. The shelves (what suits this home,
// what most homes use, what was released last, the topics) are for who is looking around: a search, a tab, a filter or an
// order puts them away, and so does a store with little in it. The Plugins page shows it for every screen at once; a screen's Plugins tab hands it
// that `screen` and gets the same index for it alone: its state on the cards, what fits it, and Add for it.
import { computed, ref, watch } from "vue";
import { editorLanguage, t, te } from "../i18n";
import { PLUGIN_TOPICS, PLUGIN_TYPES, text, type Plugin } from "../model/plugins";
import { mostUsed, newest, suited, TOPIC_ICONS, type Suits } from "../model/plugin-store";
import { meansAlso, says } from "../model/plugin-words";
import { matchesWords, prefixRank, queryWords } from "../model/search";
import { glyph } from "../model/topbar";
import PluginCard from "./PluginCard.vue";
import PluginRanks from "./plugins/PluginRanks.vue";
import PluginShelf from "./plugins/PluginShelf.vue";
import Icon from "./ui/Icon.vue";
import UiMenu from "./ui/UiMenu.vue";
import UiMenuCheck from "./ui/UiMenuCheck.vue";
import UiMenuItem from "./ui/UiMenuItem.vue";
import UiMenuLabel from "./ui/UiMenuLabel.vue";
import UiMenuSeparator from "./ui/UiMenuSeparator.vue";
import UiSwitch from "./ui/UiSwitch.vue";
import { DropdownMenuItemIndicator, DropdownMenuRadioGroup, DropdownMenuRadioItem } from "reka-ui";
import { useUiStore } from "../stores/ui";
import { usePluginsStore } from "../stores/plugins";
import type { Screen } from "../types";

// `searched` are plugins that stand somewhere else on the page already (those on the screen, above the index): only a
// search brings them up here as well, so looking for one never says it does not exist.
const props = withDefaults(defineProps<{ list: Plugin[]; chosen: string | null; screen?: Screen | null; searched?: Plugin[] }>(),
  { screen: null, searched: () => [] });
// `row`: the plugins it stood between, for the details to walk through.
const emit = defineEmits<{ open: [plugin: Plugin, row?: readonly Plugin[]] }>();

const ui = useUiStore();
const plugins = usePluginsStore();

// All of them first, so the store opens on everything it has; then a tab for each kind of plugin by what it adds (read
// from its manifest), so a countdown is never found among a board's audio parts, and what is on a screen now; under them
// the topics its makers gave, as chips; a search looks through every tab.
type Tab = "all" | (typeof PLUGIN_TYPES)[number] | "in_use";
// On a screen's own tab what it runs stands above the index, so In use has nothing to add there.
const tabs = computed<Tab[]>(() => ["all", ...PLUGIN_TYPES, ...(props.screen ? [] : ["in_use" as const])]);
const tab = ref<Tab>("all");
const chosenTopics = ref<string[]>([]);
// Most liked first by default; or the best rated, the most used, the newest, or by name. Tessera's recommendation
// (featured.yaml) breaks a tie. A plugin with too few ratings for an average goes after those with one.
const SORTS = ["popular", "rated", "used", "new", "name"] as const;
// Counting this app's plugins in the store (plugin_likes.py): the In use tab's switch.
const countingBusy = ref(false);
async function setCounting(on: boolean) {
  countingBusy.value = true;
  try { await plugins.setCounting(on); } catch (error: any) { ui.toast(error.message); } finally { countingBusy.value = false; }
}
const sort = ref<(typeof SORTS)[number]>("popular");
// Who made it: anyone, Tessera, or the community.
const MAKERS = ["all", "tessera", "community"] as const;
const maker = ref<(typeof MAKERS)[number]>("all");
// Only what fits one of the screens (or this one): on by default, the rest folds away under the list.
const fittingOnly = ref(true);
const query = ref("");
const inUse = (plugin: Plugin) => plugins.realScreens().some((screen) => plugins.installedOn(screen, plugin.id));
const inTab = (plugin: Plugin, key: Tab) => (key === "all" ? true : key === "in_use" ? inUse(plugin) : (plugin.type || "functions") === key);
// Each word typed with the words that mean the same in any language (model/plugin-words.ts).
const words = computed(() => queryWords(query.value).map((word) => ({ word, also: meansAlso(word) })));
// 0: it says every word typed; 1: it says some in other words, "vuilnis" for a waste collection; null: it does not.
// In every language its maker wrote, not only the one shown: "music" finds what the card calls muziek.
function answers(plugin: Plugin): 0 | 1 | null {
  const own = [...Object.values(plugin.name), ...Object.values(plugin.summary)];
  const topics = (plugin.topics || []).flatMap((name) => [name, t(`editor.plugins.topics.${name}`)]);
  let other = false;
  for (const { word, also } of words.value) {
    if (matchesWords([word], ...own, plugin.maintainer, plugin.id, ...topics)) continue;
    if (!says(own.join(" "), also)) return null;
    other = true;
  }
  return other ? 1 : 0;
}
const answered = computed(() => new Map([...props.list, ...(words.value.length ? props.searched : [])]
  .map((plugin) => [plugin, answers(plugin)] as const).filter((entry) => entry[1] !== null)));
const found = computed(() => [...answered.value.keys()]);
const count = (key: Tab) => found.value.filter((plugin) => inTab(plugin, key)).length;
// The topics of the plugins in this tab, each with how many: only those there are.
const topics = computed(() => {
  const counts = new Map<string, number>();
  for (const plugin of found.value.filter((p) => inTab(p, tab.value))) for (const name of plugin.topics || []) counts.set(name, (counts.get(name) || 0) + 1);
  return PLUGIN_TOPICS.filter((name) => counts.has(name)).map((name) => ({ name, n: counts.get(name)! }));
});
watch(tab, () => { chosenTopics.value = []; });
watch(topics, (list) => { chosenTopics.value = chosenTopics.value.filter((name) => list.some((item) => item.name === name)); });
const toggleTopic = (name: string, on: boolean) => {
  chosenTopics.value = on ? [...new Set([...chosenTopics.value, name])] : chosenTopics.value.filter((n) => n !== name);
};
// What narrows the list now, as pills in the bar, each with its own way out; the Filter key counts them.
const pills = computed(() => [
  ...chosenTopics.value.map((name) => ({ key: `topic-${name}`, label: t(`editor.plugins.topics.${name}`), clear: () => toggleTopic(name, false) })),
  ...(maker.value !== "all" ? [{ key: "maker", label: t(`editor.plugins.made_by.${maker.value}`), clear: () => { maker.value = "all"; } }] : []),
  ...(!fittingOnly.value ? [{ key: "fitting", label: t("editor.plugins.fitting_all"), clear: () => { fittingOnly.value = true; } }] : []),
]);
const clearAll = () => { chosenTopics.value = []; maker.value = "all"; fittingOnly.value = true; };
// Recommended first (Tessera's featured.yaml), then the most liked, then by name; or the most liked, or the newest.
const byName = (a: Plugin, b: Plugin) => text(a.name).localeCompare(text(b.name));
const inOrder = (a: Plugin, b: Plugin) => sort.value === "name" ? byName(a, b)
  : sort.value === "new" ? String(b.date || "").localeCompare(String(a.date || "")) || byName(a, b)
  : sort.value === "rated" ? (b.rating ?? -1) - (a.rating ?? -1) || (b.ratings || 0) - (a.ratings || 0) || byName(a, b)
  : sort.value === "used" ? (b.homes || 0) - (a.homes || 0) || (b.likes || 0) - (a.likes || 0) || byName(a, b)
  : (b.likes || 0) - (a.likes || 0) || Number(Boolean(b.featured)) - Number(Boolean(a.featured)) || byName(a, b);
// A search puts the plugins whose name answers it first, unless someone chose an order of their own.
const rank = (plugin: Plugin) => (words.value.length && sort.value === "popular" ? (answered.value.get(plugin) ? 4 : prefixRank(text(plugin.name), query.value)) : 0);
const order = (a: Plugin, b: Plugin) => rank(a) - rank(b) || inOrder(a, b);
const byMaker = (plugin: Plugin) => maker.value === "all" || (maker.value === "tessera" ? plugin.tessera : !plugin.tessera);
const listed = computed(() => found.value.filter((plugin) => inTab(plugin, tab.value) && byMaker(plugin)
  && (!chosenTopics.value.length || (plugin.topics || []).some((name) => chosenTopics.value.includes(name)))).sort(order));
// What fits none of this app's screens, or not this one, folds away under the list, with its reason on the card: it is still there to look
// at, never hidden the way a store hides what a phone cannot run.
const fitsHere = (plugin: Plugin, screen: Screen) => Boolean(plugins.installedOn(screen, plugin.id)) || plugins.fits(plugin, screen).ok;
const fitsSome = (plugin: Plugin) => props.screen ? fitsHere(plugin, props.screen) : !plugins.realScreens().length || inUse(plugin) || plugins.realScreens().some((screen) => plugins.fits(plugin, screen).ok);
const shown = computed(() => listed.value.filter((plugin) => !fittingOnly.value || fitsSome(plugin)));
const misfits = computed(() => (fittingOnly.value ? listed.value.filter((plugin) => !fitsSome(plugin)) : []));
// Folded until someone opens it, but open by itself when it is all there is: a search that finds only these shows them.
const misfitsSet = ref<boolean | null>(null);
const misfitsOpen = computed(() => misfitsSet.value ?? !shown.value.length);
const status = (plugin: Plugin) => (props.screen ? plugins.statusOn(plugin, props.screen) : plugins.statusOverall(plugin));
const nothing = computed(() => query.value.trim() ? t("editor.plugins.none_found", { query: query.value.trim() })
  : props.screen ? t("editor.plugins.tab.none_more")
  : tab.value === "in_use" ? t("editor.plugins.none_in_use") : t(`editor.plugins.none_in_tab.${tab.value}`));

// Add on a card goes straight to the tray for this screen, or for the only one there is; with more, it opens the details,
// which ask which. null: there is no screen it could still go on.
const couldTake = (plugin: Plugin) => (props.screen ? [props.screen] : plugins.realScreens())
  .filter((screen) => !plugins.installedOn(screen, plugin.id) && !plugins.buildingOn(screen, plugin.id) && plugins.fits(plugin, screen).ok);
const asksWhich = computed(() => !props.screen && plugins.realScreens().length > 1);
function stagedOn(plugin: Plugin) {
  const screens = couldTake(plugin);
  return screens.length && !(asksWhich.value && inUse(plugin)) ? screens.some((screen) => plugins.isSetAside(screen, plugin.id)) : null;
}
function add(plugin: Plugin) {
  if (asksWhich.value) emit("open", plugin);
  else plugins.toggleSetAside(couldTake(plugin)[0], plugin);
}

// ---- The shelves ----
// Nobody has narrowed anything, and there is more than fits in one look.
const SHELVES_FROM = 12;
const browsing = computed(() => !words.value.length && !pills.value.length && tab.value === "all" && sort.value === "popular");
// A shelf offers what someone could add: what is on the screen already, or fits none, is not news.
const offered = computed(() => props.list.length <= SHELVES_FROM ? []
  : props.list.filter((plugin) => fitsSome(plugin) && plugin.source === "index" && !(props.screen ? plugins.installedOn(props.screen, plugin.id) : inUse(plugin))));
const suits = computed(() => suited(offered.value, plugins.suits).slice(0, 12));
const ranks = computed(() => mostUsed(offered.value, 9).map((plugin) => ({ plugin, status: status(plugin), staged: stagedOn(plugin) })));
const fresh = computed(() => newest(offered.value.filter((plugin) => !suits.value.includes(plugin)), 10));
const topicTiles = computed(() => (props.list.length > SHELVES_FROM ? topics.value.filter((item) => item.n > 1).sort((a, b) => b.n - a.n) : []));
function why({ kind, name }: Suits) {
  if (kind === "domain") return t("editor.plugins.store.why.works", { name: te(`editor.domains.${name}`) ? t(`editor.domains.${name}`) : name });
  if (kind === "country") return t("editor.plugins.store.why.country", { name: new Intl.DisplayNames([editorLanguage()], { type: "region" }).of(name) || name });
  return t(`editor.plugins.store.why.${kind === "integration" ? "works" : kind}`, { name });
}
// Words to try, where a search finds nothing: each finds something in the store.
const tries = computed(() => t("editor.plugins.store.examples").split(",").map((word) => word.trim()).filter(Boolean));
function look(word: string) { clearAll(); tab.value = "all"; query.value = word; }
</script>

<template>
  <div class="plugin-index">
    <!-- One bar for finding a plugin: the search (what narrows the list shows in it as pills), the tabs by what a
         plugin adds, a Filter menu (topics, maker, only what fits) and the order. -->
    <div class="plugin-bar" id="plugin-bar" role="search">
      <label class="pb-search">
        <Icon name="magnify" />
        <span v-for="pill in pills" :key="pill.key" class="pb-pill" :data-pill="pill.key">{{ pill.label }}
          <button type="button" :aria-label="t('editor.plugins.filter_remove', { what: pill.label })" @click.prevent="pill.clear()"><Icon name="close" /></button>
        </span>
        <input id="plugin-search" v-model="query" type="search" :aria-label="t('editor.plugins.search')" :placeholder="pills.length ? '' : tries.join(', ')" autocomplete="off" spellcheck="false"
          @keydown.backspace="!query && pills.length && pills[pills.length - 1].clear()" />
      </label>
      <div class="seg pb-tabs" role="tablist" id="plugin-tabs" :aria-label="t('editor.plugins.filter')">
        <button v-for="key in tabs" :key="key" type="button" role="tab" :aria-selected="tab === key" :aria-pressed="tab === key" :data-tab="key" @click="tab = key">{{ t(`editor.plugins.tabs.${key}`) }} <small>{{ count(key) }}</small></button>
      </div>
      <span class="pb-end">
      <UiMenu align="end" width="260px">
        <template #trigger>
          <button type="button" class="pb-btn" id="plugin-filter" :class="{ on: pills.length }"><Icon name="filter-variant" />{{ t("editor.plugins.filter_button") }}<b v-if="pills.length" class="pb-count">{{ pills.length }}</b></button>
        </template>
        <template v-if="topics.length">
          <UiMenuLabel>{{ t("editor.plugins.topic_filter") }}</UiMenuLabel>
          <UiMenuCheck v-for="item in topics" :key="item.name" :data-topic="item.name" :hint="String(item.n)"
            :model-value="chosenTopics.includes(item.name)" @update:model-value="(on: boolean) => toggleTopic(item.name, on)">{{ t(`editor.plugins.topics.${item.name}`) }}</UiMenuCheck>
          <UiMenuSeparator />
        </template>
        <UiMenuLabel>{{ t("editor.plugins.made_by.label") }}</UiMenuLabel>
        <DropdownMenuRadioGroup v-model="maker">
          <DropdownMenuRadioItem v-for="key in MAKERS" :key="key" :value="key" class="ui-menu-item pb-check" :data-maker="key" @select="(e: Event) => e.preventDefault()">
            <span class="pb-tick"><DropdownMenuItemIndicator><Icon name="check" /></DropdownMenuItemIndicator></span>
            <span class="ui-menu-text">{{ t(`editor.plugins.made_by.${key}`) }}</span>
          </DropdownMenuRadioItem>
        </DropdownMenuRadioGroup>
        <template v-if="screen || plugins.realScreens().length">
          <UiMenuSeparator />
          <UiMenuCheck v-model="fittingOnly" id="plugin-fitting">{{ t(screen ? "editor.plugins.tab.fitting_only" : "editor.plugins.fitting_only") }}</UiMenuCheck>
        </template>
        <template v-if="pills.length">
          <UiMenuSeparator />
          <UiMenuItem icon="close" @select="clearAll">{{ t("editor.plugins.filter_clear") }}</UiMenuItem>
        </template>
      </UiMenu>
      <UiMenu align="end" width="200px">
        <template #trigger>
          <button type="button" class="pb-btn" id="plugin-sort"><Icon name="sort-variant" />{{ t(`editor.plugins.sort.${sort}`) }}</button>
        </template>
        <UiMenuLabel>{{ t("editor.plugins.sort.label") }}</UiMenuLabel>
        <DropdownMenuRadioGroup v-model="sort">
          <DropdownMenuRadioItem v-for="key in SORTS" :key="key" :value="key" class="ui-menu-item pb-check" :data-sort="key">
            <span class="pb-tick"><DropdownMenuItemIndicator><Icon name="check" /></DropdownMenuItemIndicator></span>
            <span class="ui-menu-text">{{ t(`editor.plugins.sort.${key}`) }}</span>
          </DropdownMenuRadioItem>
        </DropdownMenuRadioGroup>
      </UiMenu>
      </span>
    </div>
    <!-- What stands above the store while someone looks around: on a screen's tab, what that screen runs. -->
    <slot v-if="browsing" />
    <template v-if="browsing">
      <PluginShelf v-if="suits.length > 2" id="plugin-suits" :title="t('editor.plugins.store.suits')" :note="t('editor.plugins.store.suits_note')">
        <PluginCard v-for="plugin in suits" :key="plugin.id" :plugin="plugin" :status="status(plugin)" :chosen="chosen === plugin.id" :staged="stagedOn(plugin)"
          :why="why(plugins.suits[plugin.id])" @open="$emit('open', plugin, suits)" @add="add(plugin)" />
      </PluginShelf>
      <PluginRanks v-if="ranks.length > 2" :list="ranks" :chosen="chosen" @open="(plugin: Plugin) => $emit('open', plugin, ranks.map((one) => one.plugin))" @add="add" />
      <PluginShelf v-if="fresh.length > 2" id="plugin-fresh" :title="t('editor.plugins.store.fresh')">
        <PluginCard v-for="plugin in fresh" :key="plugin.id" :plugin="plugin" :status="status(plugin)" :chosen="chosen === plugin.id" :staged="stagedOn(plugin)"
          @open="$emit('open', plugin, fresh)" @add="add(plugin)" />
      </PluginShelf>
      <section v-if="topicTiles.length > 2" class="store-shelf" id="plugin-topics">
        <header class="shelf-head"><h3>{{ t("editor.plugins.topic_filter") }}</h3></header>
        <div class="topic-tiles">
          <button v-for="item in topicTiles" :key="item.name" type="button" class="topic-tile" :data-topic-tile="item.name" @click="toggleTopic(item.name, true)">
            <span class="mdi" aria-hidden="true">{{ glyph(TOPIC_ICONS[item.name]) }}</span><b>{{ t(`editor.plugins.topics.${item.name}`) }}</b><small>{{ item.n }}</small>
          </button>
        </div>
      </section>
      <header v-if="offered.length" class="shelf-head all"><h3>{{ t("editor.plugins.store.all") }}</h3><small>{{ shown.length }}</small></header>
    </template>
    <!-- In use: whether this app counts its plugins in the store, said and changed here (plugin_likes.py). -->
    <div v-if="tab === 'in_use' && plugins.sharing?.usable" class="notice plugin-counting" id="plugin-counting">
      <Icon name="home-outline" />
      <span class="notice-text"><strong>{{ t("editor.plugins.counting.label") }}</strong>{{ plugins.sharing.counting ? t("editor.plugins.counting.on_hint") : t("editor.plugins.counting.hint") }}</span>
      <UiSwitch id="plugin-counting-switch" :model-value="plugins.sharing.counting" :disabled="countingBusy" :aria-label="t('editor.plugins.counting.label')" @update:model-value="setCounting" />
    </div>
    <div v-if="shown.length || !misfits.length" class="plugin-grid" role="list">
      <PluginCard v-for="plugin in shown" :key="plugin.id" :plugin="plugin" :status="status(plugin)" :chosen="chosen === plugin.id"
        :staged="stagedOn(plugin)" @open="$emit('open', plugin, shown)" @add="add(plugin)" />
      <div v-if="!shown.length" class="pick-none store-none">
        <p>{{ nothing }}</p>
        <template v-if="words.length">
          <p class="store-tries">{{ t("editor.plugins.store.try") }} <button v-for="word in tries" :key="word" type="button" class="chip" @click="look(word)">{{ word }}</button></p>
          <p><a href="https://tessera-maxgramser.on-forge.com/wishlist" target="_blank" rel="noopener">{{ t("editor.plugins.store.wish") }}</a></p>
        </template>
      </div>
    </div>
    <!-- What does not fit: still there to look at, folded under the rest with the reason on each card. -->
    <div v-if="misfits.length" class="plugin-misfits" id="plugin-misfits">
      <button type="button" class="plugin-misfits-head" :aria-expanded="misfitsOpen" @click="misfitsSet = !misfitsOpen">
        <Icon :name="misfitsOpen ? 'chevron-down' : 'chevron-right'" />{{ t(screen ? "editor.plugins.tab.misfits" : "editor.plugins.fits_none_group", { n: misfits.length }, misfits.length) }}
      </button>
      <div v-if="misfitsOpen" class="plugin-grid" role="list">
        <PluginCard v-for="plugin in misfits" :key="plugin.id" :plugin="plugin" :status="status(plugin)" :chosen="chosen === plugin.id" @open="$emit('open', plugin, misfits)" />
      </div>
    </div>
  </div>
</template>
