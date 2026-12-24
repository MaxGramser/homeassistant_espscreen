<script setup lang="ts">
import { onKeyStroke } from "@vueuse/core";
import { computed, useTemplateRef, watch } from "vue";
import { t } from "./i18n";
import Icon from "./components/ui/Icon.vue";
import Sidebar from "./components/Sidebar.vue";
import FirstDrawing from "./components/FirstDrawing.vue";
import Toast from "./components/Toast.vue";
import CommandPalette from "./components/CommandPalette.vue";
import ConfirmDialog from "./components/ConfirmDialog.vue";
import ConnectionBar from "./components/ConnectionBar.vue";
import ScreenView from "./components/ScreenView.vue";
import EmptyState from "./components/EmptyState.vue";
import HomeView from "./components/HomeView.vue";
import AppSettingsView from "./components/AppSettingsView.vue";
import InstallerView from "./components/InstallerView.vue";
import FirmwareView from "./components/FirmwareView.vue";
import EventsView from "./components/EventsView.vue";
import OverrideView from "./components/OverrideView.vue";
import ReportPanel from "./components/ReportPanel.vue";
import ScreenIconsPanel from "./components/ScreenIconsPanel.vue";
import PluginsView from "./components/PluginsView.vue";
import WelcomeTour from "./components/WelcomeTour.vue";
import { question } from "./composables/useConfirm";
import { useSidebarStore } from "./stores/sidebar";
import { useUiStore } from "./stores/ui";
import { usePluginsStore } from "./stores/plugins";
import { inksOf, useScreenStore } from "./stores/screen";
import { applyGlassColours } from "./model/glass-colours";
import { useInventoryStore } from "./stores/inventory";
import { useDragStore } from "./stores/drag";
import { useDocumentStore } from "./stores/document";
import { useBuildsStore } from "./stores/builds";

const ui = useUiStore();
const sidebar = useSidebarStore();
const plugins = usePluginsStore();
const scr = useScreenStore();
const inv = useInventoryStore();
const dragging = useDragStore();
const doc = useDocumentStore();
const builds = useBuildsStore();
const view = computed(() => {
  if (ui.route === "#settings") return AppSettingsView;
  if (ui.route === "#new-screen") return InstallerView;
  if (ui.route === "#firmware") return FirmwareView;
  if (ui.route === "#events") return EventsView;
  if (ui.route === "#override") return OverrideView;
  if (ui.route === "#report") return ReportPanel;
  if (ui.route === "#icons") return ScreenIconsPanel;
  if (ui.route === "#plugins" && plugins.pluginsEnabled) return PluginsView;
  // Nothing chosen is the overview of every screen (app 0.4.0); a house without screens starts with the first.
  if (scr.currentScreen && doc.layout) return ScreenView;
  // A screen the address names is about to open: the overview, which starts a firmware for every screen, is not shown for
  // the moment until it has.
  const opening = scr.selected || inv.inventory.screens.some((screen) => screen.id === ui.screenNamed);
  return opening || !inv.inventory.screens.length ? EmptyState : HomeView;
});
// The sidebar of a phone closes once something in it is chosen: a screen, the overview or another page.
watch(() => [ui.route, scr.selected, ui.phone], () => { ui.sideOpen = false; });
// The editor's glass in the look of the screen it shows: dark where the screen's Dark mode is on and in ink where it is a
// screen of e-paper, as the firmware's cards on it are (model/glass-colours.ts).
watch([() => scr.currentScreen?.settings?.values?.dark_mode === true, () => inksOf(scr.currentScreen ?? undefined)],
  ([dark, inks]) => applyGlassColours(document.documentElement, dark, inks), { immediate: true });
// On a wide page the page is a card that scrolls by itself (styles/app.css "The page as a card"), so another page or
// another screen starts at its top, as the window does for the router (router.ts).
const main = useTemplateRef<HTMLElement>("main");
watch(() => [ui.route, scr.selected], () => { if (main.value) main.value.scrollTop = 0; }, { flush: "post" });
onKeyStroke("Escape", () => { ui.sideOpen = false; }, { target: document });
// The welcome tour (components/WelcomeTour.vue) opens by itself once in a browser that never showed it, as soon as the
// add-on has answered, so it lies over the editor as it is and not over its loading page.
watch(() => inv.loaded, (loaded) => { if (loaded && !ui.welcomeSeen) ui.openWelcome(); }, { immediate: true });
// ⌘K (Ctrl+K) opens the search from anywhere, unless a question of the editor's is open.
onKeyStroke((e) => (e.metaKey || e.ctrlKey) && e.key.toLowerCase() === "k" && !question.value,
  (e) => { e.preventDefault(); ui.palette = !ui.palette; }, { target: document });
</script>

<template>
  <div class="app" :class="{ dragging: dragging.active, phone: ui.phone, 'side-folded': sidebar.folded, 'side-resizing': sidebar.resizing }"
    :style="{ '--side-w': `${sidebar.shownWidth}px` }">
    <!-- On a phone the sidebar is a sheet from the left, everything it holds on a wider page, behind the menu key of
         the overview, of a screen and of every other page. -->
    <Sidebar :class="{ sheet: ui.phone, open: ui.phone && ui.sideOpen }" :inert="ui.phone && !ui.sideOpen" />
    <div v-if="ui.phone && ui.sideOpen" class="sheet-dim side-dim" @click="ui.sideOpen = false"></div>
    <main ref="main" class="main">
      <ConnectionBar />
      <header v-if="ui.phone && ui.route !== ''" class="phone-nav">
        <button type="button" class="icon-btn phone-menu-key" id="phone-menu" :aria-label="t('editor.phone.menu')" @click="ui.sideOpen = true"><Icon name="menu" /></button>
        <b>Tessera</b>
      </header>
      <!-- New screen stays as it is, behind any other page, while this browser installs a screen: it holds the cable's port,
           so a look around in Tessera breaks nothing off (stores/builds.ts installing). -->
      <KeepAlive :include="builds.installing ? ['InstallerView'] : []"><component :is="view" /></KeepAlive>
    </main>
    <FirstDrawing />
    <Toast />
    <CommandPalette />
    <ConfirmDialog />
    <WelcomeTour />
  </div>
</template>
