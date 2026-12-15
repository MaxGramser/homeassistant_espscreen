// The tiles the app draws while nobody uses the editor (docs/EMULATOR_ARCHITECTURE.md, "Drawn ahead";
// screen_manager/app/faces_ahead.py), as Settings shows them: whether it does, and how many of them stand ready. What is drawn is
// told it by composables/useLibraryAhead.ts.
import { defineStore } from "pinia";
import { ref } from "vue";
import { getJson, send } from "../api";
import { useUiStore } from "./ui";

export type Ahead = { on: boolean; total: number; ready: number; working: boolean };

export const useAheadStore = defineStore("ahead", () => {
  const view = ref<Ahead | null>(null);
  async function load() { try { view.value = await getJson<Ahead>("faces/ahead"); } catch { /* Not known now: the switch stays away. */ } }
  async function setOn(on: boolean) {
    const before = view.value;
    if (before) view.value = { ...before, on };
    try { view.value = await send<Ahead>("faces/ahead", "PUT", { on }); } catch (error) { view.value = before; useUiStore().toast(error instanceof Error ? error.message : String(error)); }
  }
  return { view, load, setOn };
});
