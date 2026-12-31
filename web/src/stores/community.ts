// The boards other people made and keep up (model/community-boards.ts): the list the Plugins page's Boards and New screen
// both show, and what one of them asks of New screen.
import { defineStore } from "pinia";
import { ref } from "vue";
import { getJson } from "../api";
import type { CommunityBoard } from "../model/community-boards";
import { useUiStore } from "./ui";

export const useCommunityStore = defineStore("community", () => {
  const boards = ref<CommunityBoard[]>([]);
  // "" until the add-on answered once; without an answer a page says so instead of "none yet".
  const state = ref<"" | "ready" | "failed">("");
  async function load(refresh = false) {
    try {
      const answer = await getJson<{ boards?: CommunityBoard[] }>(refresh ? "boards/community?refresh=1" : "boards/community");
      boards.value = Array.isArray(answer?.boards) ? answer.boards : [];
      state.value = "ready";
    } catch (error) {
      if (!boards.value.length) state.value = "failed";
      console.error("Asking for the community boards failed:", error);
    }
  }
  // What New screen is asked to open with: a board of the list, or the page that adds one from a link or a folder.
  const wish = ref<{ board: string } | "add" | null>(null);
  function setUp(board: string) { wish.value = { board }; useUiStore().go("#new-screen"); }
  function addOne() { wish.value = "add"; useUiStore().go("#new-screen"); }
  return { boards, state, load, wish, setUp, addOne };
});
