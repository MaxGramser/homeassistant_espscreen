// The boards other people made and keep up (model/community-boards.ts): the list the Plugins page's Boards and New screen
// both show, and what one of them asks of New screen.
import { defineStore } from "pinia";
import { ref } from "vue";
import { getJson, send } from "../api";
import type { BoardNumbers, BoardSharing, CommunityBoard } from "../model/community-boards";
import { useUiStore } from "./ui";

export const useCommunityStore = defineStore("community", () => {
  const boards = ref<CommunityBoard[]>([]);
  // "" until the add-on answered once; without an answer a page says so instead of "none yet".
  const state = ref<"" | "ready" | "failed">("");
  async function load(refresh = false) {
    try {
      const answer = await getJson<{ boards?: CommunityBoard[]; sharing?: BoardSharing }>(refresh ? "boards/community?refresh=1" : "boards/community");
      boards.value = Array.isArray(answer?.boards) ? answer.boards : [];
      sharing.value = answer?.sharing || null;
      state.value = "ready";
    } catch (error) {
      if (!boards.value.length) state.value = "failed";
      console.error("Asking for the community boards failed:", error);
    }
  }
  // Hearts, stars and counting (board_numbers.py). A heart that has no yes yet asks for it in the board's details.
  const sharing = ref<BoardSharing | null>(null);
  const likeAsk = ref<string | null>(null);
  function told(id: string, numbers: BoardNumbers) {
    boards.value = boards.value.map((board) => (board.id === id ? { ...board, ...numbers } : board));
  }
  async function like(board: CommunityBoard, on: boolean, consent = false) {
    told(board.id, await send<BoardNumbers>(`boards/community/${board.id}/like`, "PUT", { like: on, consent }));
    if (on && sharing.value) sharing.value = { ...sharing.value, consented: true };
  }
  async function rate(board: CommunityBoard, stars: number | null) {
    told(board.id, await send<BoardNumbers>(`boards/community/${board.id}/rating`, "PUT", { stars }));
  }
  async function setCounting(on: boolean) {
    sharing.value = (await send<{ sharing: BoardSharing }>("boards/community/counting", "PUT", { on })).sharing;
  }
  // What New screen is asked to open with: a board of the list, or the page that adds one from a link or a folder.
  const wish = ref<{ board: string } | "add" | null>(null);
  function setUp(board: string) { wish.value = { board }; useUiStore().go("#new-screen"); }
  function addOne() { wish.value = "add"; useUiStore().go("#new-screen"); }
  return { boards, state, load, sharing, likeAsk, like, rate, setCounting, wish, setUp, addOne };
});
