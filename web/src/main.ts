import { createPinia } from "pinia";
import { createApp, h } from "vue";
import { ConfigProvider } from "reka-ui";
import App from "./App.vue";
import "./styles/tokens.css";
import "./styles/app.css";
import "./styles/rtl.css";
import { editorDir, i18n, setEditorLanguage } from "./i18n";
import { boot } from "./boot";
import { applyGlassColours } from "./model/glass-colours";
import { restoreKeptRoute, router } from "./router";
import { standApart } from "./own-worker";

// The page draws once its language is there, so it never flashes English first, and the first request already asks the
// add-on for that language (app 0.2.90), and once the router has read the address, so a reload on a screen never draws
// the overview first. The stores (Pinia) are there before the page mounts and before boot starts what they follow.
// The screen's own colours for the glass the editor draws (model/glass-colours.ts), before anything draws it.
applyGlassColours();
// Before any request: Home Assistant's service worker no longer stands between the editor and them (own-worker.ts).
standApart();
setEditorLanguage().finally(async () => {
  const root = { render: () => h(ConfigProvider, { dir: editorDir() }, { default: () => h(App) }) };
  const app = createApp(root).use(createPinia()).use(i18n).use(router);
  await router.isReady();
  await restoreKeptRoute();
  app.mount("#app");
  boot();
});
