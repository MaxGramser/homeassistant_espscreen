// What waits for one screen: its firmware and its plugins, done together in one build (the add-on's update_everything).
// The card at the top of its Plugins tab (plugins/ScreenUpdates.vue) and a plugin's details (plugins/PluginOnScreen.vue)
// offer the same thing, counted the same way.
import { computed } from "vue";
import { needsUpdate } from "../model/screen-status";
import { useBuildsStore } from "../stores/builds";
import { usePluginsStore } from "../stores/plugins";
import type { Screen } from "../types";

export function useScreenUpdates(screen: () => Screen) {
  const plugins = usePluginsStore(), builds = useBuildsStore();
  const list = computed(() => plugins.updatesOn(screen()));
  // The firmware's update, when this app can build the screen (it has its YAML) and it is not on its way already.
  const firmware = computed(() => {
    const one = screen();
    return needsUpdate(one) && one.update?.profile && !builds.buildOf(one) ? one.update.target : null;
  });
  const count = computed(() => list.value.length + (firmware.value ? 1 : 0));
  // The ones that ask for other rights go only with the person's yes.
  const asking = computed(() => list.value.filter((p) => plugins.needsConsent(screen(), p)));
  const agreed = computed(() => asking.value.every((p) => plugins.consented[p.id]));
  const go = () => void plugins.updateEverything(screen(), list.value);
  return { list, firmware, count, asking, agreed, go };
}
