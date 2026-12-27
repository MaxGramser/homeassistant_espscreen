// What a store does by itself while the page is open (its watchers, its clocks, what it hears of the window): begun once
// the page is on the screen (stores/session.ts start), not when the store is first asked for, and stopped as a whole. A
// second start while it runs is the same one, and a store that goes takes it along.
import { effectScope, onScopeDispose } from "vue";

/** The store's `start`: runs `run` in a scope of its own and gives back what stops it. */
export function useStarted(run: () => void) {
  let stop: (() => void) | null = null;
  onScopeDispose(() => stop?.());
  return () => {
    if (stop) return stop;
    const scope = effectScope(true);
    scope.run(run);
    stop = () => { stop = null; scope.stop(); };
    return stop;
  };
}
