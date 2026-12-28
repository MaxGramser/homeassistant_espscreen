// The editor's pictures kept in the app for every browser (screen_manager/app/face_store.py, docs/EMULATOR_ARCHITECTURE.md
// "Kept in the app"). A browser keeps what its firmware drew (face-cache.ts), but only for itself: a phone opened for
// the first time drew a whole library again, and drawing is what a phone is slowest at. So what one browser drew is
// handed to the app, and another asks the app before it draws.
//
// The order is: this browser's own keeping, then the app's, then the firmware. Nothing here is needed: an app that
// does not answer, or one from before this, leaves the editor drawing as it did.
//
// Never a picture a camera made: the card of a camera or an image entity, and any other card whose key names one (a
// plugin's tile of a camera, a tile with one in its options). It stays in the browser that showed it (`shareable`, and
// the app takes none either).
import { send } from "../api";
import type { KeptFace } from "./face-cache";
import { answered } from "./within";

// The app answers these at once; one that does not is taken as an app that keeps nothing, never waited for.
const APP_WAIT = 10000;

/** Sixteen hex digits for a text, as the app names what it keeps (face_store.py name): two rounds of FNV-1a over its
 * UTF-8 bytes. The app sends the names it has, so the editor knows what to ask for without sending a key. */
export function faceName(text: string): string {
  let first = 0x811c9dc5, second = 0x9747b28c;
  for (const byte of new TextEncoder().encode(text)) {
    first = Math.imul(first ^ byte, 0x01000193) >>> 0;
    second = Math.imul(second ^ byte, 0x01000193) >>> 0;
    second = ((second << 5) | (second >>> 27)) >>> 0;
  }
  return first.toString(16).padStart(8, "0") + second.toString(16).padStart(8, "0");
}

// The entities whose picture is one of somebody's home, wherever a text names one: as a tile's own entity, as a plugin
// tile's, or in an option (face_store.py PRIVATE).
const PRIVATE = /"(?:camera|image)\.[a-z0-9_]/;
/** Whether something (a tile, a page) names a camera or an image entity anywhere in it. */
export const showsCamera = (thing: unknown) => PRIVATE.test(JSON.stringify(thing) ?? "");
/** Whether the picture of this key may leave the browser: a tile's card or an overview picture, of no camera, and no
 * page of a draft (which is this browser's own). */
export function shareable(key: string): boolean {
  try {
    const parts = JSON.parse(key) as unknown[];
    return Array.isArray(parts) && parts.length >= 3 && typeof parts[0] === "string" && parts[1] !== "page" && !PRIVATE.test(key);
  } catch { return false; }
}

type Wire = Omit<KeptFace, "blob" | "glass" | "at"> & { png: string };
const toBase64 = (blob: Blob) => new Promise<string>((resolve) => {
  const reader = new FileReader();
  reader.onload = () => resolve(String(reader.result).split(",")[1] ?? "");
  reader.onerror = () => resolve("");
  reader.readAsDataURL(blob);
});
function fromBase64(text: string): Blob {
  const raw = atob(text), bytes = new Uint8Array(raw.length);
  for (let i = 0; i < raw.length; i++) bytes[i] = raw.charCodeAt(i);
  return new Blob([bytes], { type: "image/png" });
}

// The names the app keeps for a glass, asked once a visit; what this browser handed in since is added.
const lists = new Map<string, Promise<Set<string>>>();
/** The names of what the app keeps for a glass. An app that does not answer keeps nothing. */
export function sharedNames(glass: string): Promise<Set<string>> {
  let list = lists.get(glass);
  if (!list) {
    list = answered(APP_WAIT, (signal) => send<{ have?: string[] }>("faces/look", "POST", { glass }, { signal })).then((answer) => new Set(answer?.have ?? []), () => new Set<string>());
    lists.set(glass, list);
  }
  return list;
}

// One question holds at most this many keys (face_store.py MOST_KEYS).
const MOST_KEYS = 60;
/** The pictures the app keeps of these keys, as a browser handed them in. */
export async function sharedFaces(glass: string, keys: string[]): Promise<KeptFace[]> {
  const found: KeptFace[] = [];
  for (let from = 0; from < keys.length; from += MOST_KEYS) {
    const answer = await answered(APP_WAIT, (signal) => send<{ faces?: Wire[] }>("faces/look", "POST", { glass, keys: keys.slice(from, from + MOST_KEYS) }, { signal })).catch(() => null);
    for (const face of answer?.faces ?? []) {
      try {
        const { png, ...rest } = face;
        found.push({ ...rest, glass, blob: fromBase64(png), at: Date.now() });
      } catch { /* Not a picture: it is drawn. */ }
    }
  }
  return found;
}

// What this browser drew and the app does not have yet, handed in a few at a time once the page is at rest: never in
// the way of a layout or a picture the editor is waiting for.
const waiting = new Map<string, KeptFace>();
const AT_REST = 2500, MOST_FACES = 12, MOST_SIZE = 900 * 1024;
let timer: ReturnType<typeof setTimeout> | undefined, sending = false;
/** Hand a picture to the app, if it may leave the browser and the app does not have it. */
export async function shareFace(face: KeptFace): Promise<void> {
  if (!shareable(face.key) || face.blob.size > MOST_SIZE) return;
  const names = await sharedNames(face.glass);
  if (names.has(faceName(face.key))) return;
  waiting.set(face.key, face);
  timer ??= setTimeout(() => void hand(), AT_REST);
}
async function hand() {
  timer = undefined;
  if (sending) return;
  sending = true;
  try {
    while (waiting.size) {
      // One glass at a time, and no more at once than the app takes in one request.
      const [first] = waiting.values(), batch: KeptFace[] = [];
      let size = 0;
      for (const face of waiting.values()) {
        if (face.glass !== first!.glass || batch.length >= MOST_FACES || size + face.blob.size > MOST_SIZE) continue;
        batch.push(face); size += face.blob.size;
      }
      for (const face of batch) waiting.delete(face.key);
      const faces: Wire[] = [];
      for (const { blob, glass: _glass, at: _at, ...rest } of batch) {
        const png = await toBase64(blob);
        if (png) faces.push({ ...rest, png });
      }
      const answer = await answered(APP_WAIT * 2, (signal) => send<{ kept?: number }>("faces/keep", "POST", { glass: first!.glass, faces }, { signal })).catch(() => null);
      // An app that does not take them is not asked again in this visit.
      if (!answer) { waiting.clear(); return; }
      const names = await sharedNames(first!.glass);
      for (const face of batch) names.add(faceName(face.key));
    }
  } finally { sending = false; }
}

/** For tests: forget what was asked and what waits. */
export function forgetShared() {
  lists.clear(); waiting.clear();
  if (timer) clearTimeout(timer);
  timer = undefined; sending = false;
}
