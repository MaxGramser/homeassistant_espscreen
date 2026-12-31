// Asking a screen how far its board's step is (docs/BOARD_STEPS.md), for the page of a step the screen itself sees done.
import { send } from "../api";
import { useInventoryStore } from "../stores/inventory";
import type { BoardStep, Screen } from "../types";

export function useStepAsk(step: () => BoardStep | null, screen: () => Screen | null) {
  const inv = useInventoryStore();
  /** Asks the screen now, and takes what it says into the inventory. The step as the screen has it, or null. */
  return async function askScreen(): Promise<BoardStep | null> {
    const now = screen();
    if (!now) return null;
    try {
      const answer = await send<{ steps: BoardStep[] }>(`screens/${encodeURIComponent(now.id)}/steps`, "POST");
      const steps = answer?.steps || [];
      inv.inventory = { ...inv.inventory, screens: inv.inventory.screens.map((one) => (one.id === now.id ? { ...one, steps } : one)) };
      return steps.find((one) => one.id === step()?.id) || null;
    } catch {
      return null;
    }
  };
}
