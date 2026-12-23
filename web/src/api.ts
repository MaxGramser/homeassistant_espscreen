// Relative URLs on purpose: the page lives under Home Assistant's ingress path
// (/api/hassio_ingress/<token>/) and on http://127.0.0.1:8099 in SCREEN_DEV; `api/...`
// resolves against the page in both. Writes carry the CSRF token the inventory handed out.
import { editorLanguage, t } from "./i18n";
import { answered } from "./model/within";

let csrf = "";
export function setCsrf(token: string) {
  csrf = token || "";
}

// What is on its way to the app now, and since when. A request that is given up says so on the console with the others
// that were out with it: several that all waited is a browser with no connection left for them (it keeps six to one host
// over plain http, for every tab of Home Assistant together), one alone is the app taking long over that one.
const flying = new Map<number, { path: string; since: number }>();
let flights = 0;
const seconds = (since: number) => Math.round((performance.now() - since) / 100) / 10;
/** The requests that are out, each with how long: "inventory 20.1 s, states 3 s". */
export const outNow = () => [...flying.values()].map((one) => `${one.path} ${seconds(one.since)} s`).join(", ");
// Only one that waited: a request ended at once by who left the page (a preview that closes) is nothing to tell.
const TOLD_FROM = 3;
/** The failure of a request that was ended (model/within.ts): the reason it was ended for, in our own words. A browser
 * may say its own instead ("Fetch is aborted" in Safari), which tells nobody what was waited for. */
function ended(path: string, since: number, signal: AbortSignal | null | undefined, failure: unknown): unknown {
  if (!signal?.aborted) return failure;
  const others = outNow();
  if (seconds(since) >= TOLD_FROM) console.warn(`api: ${path.split("?")[0]} was given up after ${seconds(since)} s${document.visibilityState === "hidden" ? ", in a hidden tab" : ""}; out with it: ${others || "nothing"}`);
  return typeof signal.reason?.message === "string" ? signal.reason : failure;
}
/** `work` as a request that is out meanwhile. */
async function out<T>(path: string, signal: AbortSignal | null | undefined, work: () => Promise<T>): Promise<T> {
  const id = ++flights, since = performance.now();
  flying.set(id, { path: path.split("?")[0], since });
  // One that was ended is out no more, whether or not the browser says so.
  const gone = () => flying.delete(id);
  signal?.addEventListener("abort", gone, { once: true });
  try { return await work(); } catch (e) { gone(); throw ended(path, since, signal, e); } finally { gone(); signal?.removeEventListener("abort", gone); }
}

export async function api(path: string, options: RequestInit = {}): Promise<Response> {
  const response = await out(path, options.signal, () => fetch(`api/${path}`, {
    ...options,
    headers: {
      "Content-Type": "application/json",
      "X-Screen-CSRF": csrf,
      // The add-on writes its own texts, such as its labels and errors, in the editor's language (app 0.2.90).
      "X-ESP-Screens-Language": editorLanguage(),
      ...(options.headers as Record<string, string> | undefined),
    },
  }));
  if (!response.ok) {
    // Any answer with a JSON {"error": "..."} says what went wrong, such as Home Assistant refusing an action (400) or
    // not answering in time (503, app 0.2.78); anything else, like an error page of the ingress proxy, gets this one.
    let message = t("editor.api.failed");
    try {
      const error = (await response.json())?.error;
      if (typeof error === "string" && error.trim()) message = error;
    } catch { /* not JSON (an error page of the proxy): the general message stands */ }
    throw new Error(message);
  }
  return response;
}

// A read ends after a time of its own (model/within.ts): the app can go away under an open page, and a read that is never
// answered held whatever waited for it, and one of the browser's six connections to Home Assistant, for as long as the page
// stood: the first inventory ("Loading your configuration…"), what an entity can do (a library tile is not asked for before
// that is known) and the library's states. Whoever asked asks again. `wait`: how long, for a read that may take longer.
export const READ_WAIT = 20000;
export const getJson = async <T = any>(path: string, wait = READ_WAIT): Promise<T> =>
  answered(wait, async (signal) => (await api(path, { signal })).json());
export const send = async <T = any>(path: string, method: string, body?: unknown, extra: RequestInit = {}): Promise<T> => {
  const response = await api(path, { method, body: body === undefined ? undefined : JSON.stringify(body), ...extra });
  // The answer's text is part of the wait: an answer that began and never ended is given up as one that never came.
  const text = await out(path, extra.signal, () => response.text());
  return (text ? JSON.parse(text) : null) as T;
};
