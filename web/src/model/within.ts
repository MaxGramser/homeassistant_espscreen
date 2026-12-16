// A request that is given up after a while. The app can go away under an open page (it restarts for an update): a
// request that was under way then may never be answered, and the browser waits for it for as long as the page stands.
// Whatever counted on its answer waited with it: the preview drew nothing more and asked nothing more, and over plain
// http, where a browser keeps six connections to one host, a few such requests left none for any other. So the
// requests the editor makes by itself, again and again, end after a time of their own; the one who made it asks again.
// Not the ones a person starts and the app may take long over (a save waits for the screen's answer).

import { t } from "../i18n";

/** Why a request ended that was waited for long enough, in words that can be shown. */
export const noAnswer = () => new DOMException(t("editor.api.no_answer"), "AbortError");

/** A signal that ends after `ms`, or when `also` ends. `done()` when the answer is in. */
export function within(ms: number, also?: AbortSignal): { signal: AbortSignal; done(): void } {
  const stop = new AbortController(), give = () => stop.abort(noAnswer()), timer = setTimeout(give, ms);
  also?.addEventListener("abort", give, { once: true });
  if (also?.aborted) give();
  return { signal: stop.signal, done: () => { clearTimeout(timer); also?.removeEventListener("abort", give); } };
}

/** What `ask` answers, or its failure once `ms` have passed: `ask` gets the signal to hand to its request. */
export async function answered<T>(ms: number, ask: (signal: AbortSignal) => Promise<T>): Promise<T> {
  const wait = within(ms);
  // The answer or the end of the wait, whichever is first: not left to the request alone to notice that it was ended.
  const ended = new Promise<never>((_resolve, reject) => wait.signal.addEventListener("abort", () => reject(noAnswer()), { once: true }));
  try { return await Promise.race([ask(wait.signal), ended]); } finally { wait.done(); }
}
