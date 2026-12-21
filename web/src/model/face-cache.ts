// The cards the firmware drew, kept in this browser between visits (stores/faces.ts). Starting the firmware takes a
// few seconds, more on a slow tablet; a card that was drawn last time is shown at once, dimmed, until the firmware has
// drawn it again. Kept by the face's own key (stores/faces.ts faceKey: what is drawn, for which glass), so a tile moved,
// copied or shown in the library finds the one picture, and found again by its glass; in the browser's own database
// (IndexedDB), apart from the room the drafts are kept in. Nothing here is needed: where the database is not there, or
// is full, every call answers as if nothing was kept.
//
// And nothing waits for it. A browser's database answers in its own time, one transaction after another: with three
// thousand pictures in it a single count took 21 seconds in Chrome behind what the editor itself had queued there (it read
// the whole store at every change of screen to find the old ones, and wrote every living card again each twenty seconds),
// and the library drew nothing for 54 seconds (2026-12-14). So a glass is asked for its keys alone, a picture is read when
// its card comes near, many go in with one transaction, old ones are found by their date without being read, once a
// visit, and every answer that is late is no answer (ANSWER).
import type { FaceParts } from "../stores/faces";
import { hold } from "./canvas-room";

const DATABASE = "tessera-faces", STORE = "faces";
// A face not shown for this long goes, and so does the oldest past this many.
// Every card of a page is a face (stores/faces.ts), so a house of several screens keeps a good many.
const KEEP_MS = 30 * 86400 * 1000, MOST = 4000;

export type KeptFace = { key: string; glass: string; blob: Blob; width: number; height: number; columns: number; rows: number; at: number; parts?: FaceParts; blocks?: string };

// An answer of the database that takes longer than this is not waited for.
const ANSWER = 1500;
const soon = <T>(answer: Promise<T>, otherwise: T) => Promise.race([answer, new Promise<T>((resolve) => setTimeout(() => resolve(otherwise), ANSWER))]);

let opened: Promise<IDBDatabase | null> | undefined;
function open(): Promise<IDBDatabase | null> {
  opened ??= new Promise((resolve) => {
    try {
      if (typeof indexedDB === "undefined") return resolve(null);
      // Version 3: found by its date as well. What an earlier version kept is let go; it is drawn again, or the app has it.
      const request = indexedDB.open(DATABASE, 3);
      request.onupgradeneeded = () => {
        if (request.result.objectStoreNames.contains(STORE)) request.result.deleteObjectStore(STORE);
        const store = request.result.createObjectStore(STORE, { keyPath: "key" });
        store.createIndex("glass", "glass"); store.createIndex("at", "at");
      };
      // Another tab with a later version of the editor gets its way: this one goes on without.
      request.onsuccess = () => { request.result.onversionchange = () => { request.result.close(); opened = Promise.resolve(null); }; resolve(request.result); };
      request.onerror = request.onblocked = () => resolve(null);
    } catch { resolve(null); }
  });
  return opened;
}
const done = <T>(request: IDBRequest<T>) => new Promise<T | null>((resolve) => {
  request.onsuccess = () => resolve(request.result);
  request.onerror = () => resolve(null);
});

/** The keys of the faces kept for one glass: which there are, without reading one. */
export async function keptKeys(glass: string): Promise<string[]> {
  return soon((async () => {
    const database = await open();
    if (!database) return [];
    try {
      return ((await done(database.transaction(STORE).objectStore(STORE).index("glass").getAllKeys(glass))) ?? []) as string[];
    } catch { return []; }
  })(), []);
}

/** The faces kept under these keys, those there are. */
export async function keptFaces(keys: string[]): Promise<KeptFace[]> {
  if (!keys.length) return [];
  return soon((async () => {
    const database = await open();
    if (!database) return [];
    try {
      const store = database.transaction(STORE).objectStore(STORE);
      return (await Promise.all(keys.map((key) => done(store.get(key) as IDBRequest<KeptFace | undefined>)))).filter((face): face is KeptFace => Boolean(face));
    } catch { return []; }
  })(), []);
}

/** A picture as it is kept: what a canvas shows now, or null when the browser cannot make one of it. */
export async function faceOfCanvas(glass: string, key: string, canvas: HTMLCanvasElement, columns: number, rows: number, parts: FaceParts = {}, blocks?: string): Promise<KeptFace | null> {
  const { width, height } = canvas, done = hold(canvas);
  const blob = await new Promise<Blob | null>((resolve) => { try { canvas.toBlob(resolve, "image/png"); } catch { resolve(null); } });
  done();
  return blob && { key, glass, blob, width, height, columns, rows, at: Date.now(), parts, ...(blocks === undefined ? {} : { blocks }) };
}

/** Keep faces as they came, in one go: ones this browser made into a picture, or ones the app kept of another browser's. */
export async function storeFaces(faces: KeptFace[]): Promise<void> {
  const database = faces.length ? await open() : null;
  if (!database) return;
  try {
    const transaction = database.transaction(STORE, "readwrite"), store = transaction.objectStore(STORE);
    for (const face of faces) store.put(face);
    await new Promise<void>((resolve) => { transaction.oncomplete = transaction.onerror = transaction.onabort = () => resolve(); });
  } catch { /* A full database keeps what it has. */ }
}

/** Keep a face as it is drawn now. The answer is what was kept, for whoever hands it on (shared-faces.ts). */
export async function keepFace(glass: string, key: string, canvas: HTMLCanvasElement, columns: number, rows: number, parts: FaceParts = {}, blocks?: string): Promise<KeptFace | null> {
  const face = await faceOfCanvas(glass, key, canvas, columns, rows, parts, blocks);
  if (face) void storeFaces([face]);
  return face;
}

let tidied = false;
/** Old faces go: the ones not kept again for a month, and the oldest past the most this keeps. Once a visit, and by
 * their dates alone: no picture is read for it. */
export async function forgetOldFaces(): Promise<void> {
  if (tidied) return;
  tidied = true;
  const database = await open();
  if (!database) return;
  try {
    const store = database.transaction(STORE, "readwrite").objectStore(STORE);
    let over = ((await done(store.count())) ?? 0) - MOST;
    const request = store.index("at").openKeyCursor();
    request.onsuccess = () => {
      const cursor = request.result;
      if (!cursor || (over <= 0 && Number(cursor.key) > Date.now() - KEEP_MS)) return;
      store.delete(cursor.primaryKey);
      over -= 1;
      cursor.continue();
    };
  } catch { /* Nothing to forget. */ }
}
