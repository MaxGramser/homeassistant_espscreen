// The photos kept for buttons (docs/BUTTON.md, "A picture"; the add-on's button_images.py, api/button-images): the
// list the button's settings choose from, a photo added from a file (picked, dropped on a button or pasted), and one
// taken out of the list. The add-on keeps them for good, in its own data, so every screen and every editor has them.
import { defineStore } from "pinia";
import { ref } from "vue";
import { api, getJson, send } from "../api";
import { t } from "../i18n";
import { useUiStore } from "./ui";

export type ButtonImage = { id: string; width: number; height: number; dim: number; added?: number };
type View = { images: ButtonImage[] };

// The largest file the add-on takes (button_images.MOST_BYTES).
export const BUTTON_IMAGE_MOST_BYTES = 16 * 1024 * 1024;

/** A kept photo's address: as it is, or drawn for a key's face of `width` x `height` with its words' place darkened
 * as the screen gets it (button_images.for_place). */
export function buttonImageUrl(id: string, size?: { width: number; height: number; align?: string }) {
  if (!size) return `api/button-images/${id}`;
  return `api/button-images/${id}?w=${Math.round(size.width)}&h=${Math.round(size.height)}&align=${size.align ?? "center"}`;
}

/** A photo for a CSS custom property: its whole address from the page's own (behind ingress too). A url() in a custom
 * property is read against the stylesheet that uses it, which a build puts in assets/, so a relative "api/..." there
 * would be assets/api/... and show nothing (12-10). */
export function cssUrl(path: string, base = document.baseURI) {
  return `url("${new URL(path, base).href}")`;
}

export const useButtonImagesStore = defineStore("buttonImages", () => {
  const ui = useUiStore();
  const images = ref<ButtonImage[]>([]);
  const loaded = ref(false);
  const busy = ref(false);

  async function load() {
    try {
      images.value = (await getJson<View>("button-images")).images;
      loaded.value = true;
    } catch (error) {
      ui.toast((error as Error).message);
    }
  }
  /** Keeps a photo from a file: its id, or "" when the add-on refused it (it says why). */
  async function add(file: Blob): Promise<string> {
    if (file.size > BUTTON_IMAGE_MOST_BYTES) {
      ui.toast(t("editor.tile.button.photo_too_large"));
      return "";
    }
    busy.value = true;
    try {
      const answer = await api("button-images", { method: "POST", body: file, headers: { "Content-Type": file.type || "application/octet-stream" } });
      const result = (await answer.json()) as View & { id: string };
      images.value = result.images;
      loaded.value = true;
      return result.id;
    } catch (error) {
      ui.toast((error as Error).message);
      return "";
    } finally {
      busy.value = false;
    }
  }
  async function remove(id: string) {
    try {
      images.value = (await send<View>(`button-images/${id}`, "DELETE")).images;
    } catch (error) {
      ui.toast((error as Error).message);
    }
  }
  return { images, loaded, busy, load, add, remove };
});
