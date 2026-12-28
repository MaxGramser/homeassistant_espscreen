// Who draws the editor's tiles (docs/EMULATOR_ARCHITECTURE.md, "Who draws"). This browser does, with the screens' own
// firmware (components/FirmwarePreview.vue): nothing is quicker, and the app's machine is often a Raspberry Pi. The app
// does (components/AppPreview.vue, screen_manager/app/face_drawer.py) where a browser cannot, where the firmware ended
// here more than once, or where somebody asked for it in this browser (Settings, Drawing the tiles: a slow tablet). Where
// neither can, the tiles stand with their icon and name (TileFace.vue) and everything else works.
//
// Whoever shows something the firmware drew asks `byApp` which of the two components it puts there; both are asked the same
// and answer the same.
import { defineStore } from "pinia";
import { computed, ref } from "vue";
import { flagSerializer, usePreference } from "../composables/usePreference";

/** Whether this browser can run the firmware: WebAssembly, and what unpacks its files (wasm/load.ts). An iPad before
 * iPadOS 16.4 lacks the second. */
export const canDraw = () => typeof WebAssembly === "object" && typeof DecompressionStream === "function";

// A firmware that ended once is started again (GlassFaces.vue). This many times within this long, and it will not stay.
const MOST = 2, WITHIN = 5 * 60000;
// The app that said it cannot (no internet for what it needs, too little memory) is asked again after this long.
const PAUSE = 60000;

export const useWhoDrawsStore = defineStore("who-draws", () => {
  const able = canDraw();
  /** Asked for by the person, in this browser alone. */
  const asked = usePreference("esp-screens.app-draws", false, { serializer: flagSerializer });
  const ended: number[] = [], gaveUp = ref(false), away = ref(false);
  const byApp = computed(() => !able || ((asked.value || gaveUp.value) && !away.value));
  // What the app still fetches before it can draw, once in its life: how much of it is in, or null.
  const preparing = ref<number | null>(null);

  /** The firmware ended in this browser, or never came. */
  function browserEnded(now = Date.now()) {
    ended.push(now);
    while (ended.length && now - ended[0]! > WITHIN) ended.shift();
    if (ended.length >= MOST) gaveUp.value = true;
  }
  /** The app cannot draw now: this browser does it again where it can, and after a while the app is asked anew. */
  function appCannot() {
    preparing.value = null;
    if (!able || away.value) return;
    away.value = true;
    setTimeout(() => { away.value = false; }, PAUSE);
  }
  return { able, asked, byApp, preparing, browserEnded, appCannot };
});
