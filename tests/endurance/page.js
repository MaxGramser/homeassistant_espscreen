// Someone who leaves the editor open: from screen to screen, down the library and back, again and again. Runs before the
// editor's own script and works the page as a person does, by what stands on it; the editor knows nothing of it.
//
// What it watches:
// - `waits`: how long a jump shows a card that is still to come, in milliseconds.
// - `pixels`: the most that stands on canvases at one time, in bytes. Every canvas ever made is held here, so one that
//   was let go of without being emptied counts for good. That is what Safari may do: it keeps a canvas that nobody uses for as
//   long as it likes and then draws in none (docs/EMULATOR_ARCHITECTURE.md, "What is shown is what is held").
(() => {
  const asked = new URLSearchParams(location.search), ROUNDS = Number(asked.get("rounds") || 5), KEPT = Number(asked.get("kept") || 3200);
  const JUMPS = 5, LONGEST = 30000;
  const sleep = (ms) => new Promise((done) => setTimeout(done, ms));
  const say = (what) => fetch("endurance", { method: "POST", body: JSON.stringify(what) }).catch(() => {});
  const troubles = [];
  addEventListener("error", (event) => troubles.push(String(event.message)));
  addEventListener("unhandledrejection", (event) => troubles.push(String(event.reason?.message || event.reason)));

  const canvases = [], make = document.createElement.bind(document);
  document.createElement = (name, options) => {
    const made = make(name, options);
    if (String(name).toLowerCase() === "canvas") canvases.push(made);
    return made;
  };
  const standing = () => canvases.reduce((sum, canvas) => sum + canvas.width * canvas.height * 4, 0);
  let most = 0;
  setInterval(() => { most = Math.max(most, standing()); }, 250);

  // A browser that was here before: as many pictures of other glasses as a month of editing leaves.
  async function fill() {
    const database = await new Promise((open) => { const request = indexedDB.open("tessera-faces"); request.onsuccess = () => open(request.result); request.onerror = () => open(null); });
    if (!database?.objectStoreNames.contains("faces")) { database?.close(); return 0; }
    const bytes = crypto.getRandomValues(new Uint8Array(20000)), change = database.transaction("faces", "readwrite"), store = change.objectStore("faces");
    for (let n = 0; n < KEPT; n++) store.put({ key: JSON.stringify([`old:${n % 7}`, "firmware:x", `sensor.s${n}`, 1, 1]), glass: `old:${n % 7}`, blob: new Blob([bytes]), width: 100, height: 100, columns: 1, rows: 1, at: Date.now() - n * 1000 });
    await new Promise((done) => { change.oncomplete = change.onerror = change.onabort = done; });
    database.close();
    return KEPT;
  }

  // The cards in sight that still turn their spinner.
  const waiting = () => [...document.querySelectorAll(".face-wait:not(.still)")].filter((card) => { const at = card.getBoundingClientRect(); return at.width && at.bottom > 0 && at.top < innerHeight; }).length;
  async function settled() {
    const began = performance.now();
    await sleep(150);
    while (performance.now() - began < LONGEST) {
      if (!waiting()) { await sleep(60); if (!waiting()) break; }
      await sleep(40);
    }
    return Math.round(performance.now() - began);
  }
  const shelf = () => {
    for (let part = document.querySelector(".lib-strip"); part && part !== document.body; part = part.parentElement)
      if (/auto|scroll/.test(getComputedStyle(part).overflowY) && part.scrollHeight > part.clientHeight + 50) return part;
    return null;
  };
  const screens = () => [...document.querySelectorAll(".screen-item .nav-item")];

  async function run() {
    const limit = performance.now() + 60000;
    while (screens().length < 4 || !document.querySelector(".nav-item")) { if (performance.now() > limit) throw new Error("the editor never showed its screens"); await sleep(200); }
    // What greets someone who is here for the first time.
    for (let look = 0; look < 10 && !document.querySelector(".welcome-close"); look++) await sleep(200);
    for (const close of document.querySelectorAll(".welcome-close, .funding-close")) close.click();
    await sleep(500);
    const kept = await fill(), count = screens().length, rounds = [];
    for (let round = 0; round < ROUNDS; round++) {
      const waits = [], tops = [];
      for (let screen = 0; screen < count; screen++) {
        screens()[screen].click();
        waits.push(await settled());
        for (let jump = 1; jump <= JUMPS; jump++) {
          const scroller = shelf();
          if (!scroller) throw new Error("the library does not scroll");
          scroller.scrollTop = ((round % 3) * JUMPS + jump) * 1300;
          waits.push(await settled());
          tops.push(Math.round(scroller.scrollTop));
        }
      }
      // `cards`: the library's tiles that stand on the page with their card, `places` every tile's place (LibraryShelf.vue).
      rounds.push({ waits, furthest: Math.max(...tops), pixels: most, now: standing(), places: document.querySelectorAll(".shelf").length,
        cards: document.querySelectorAll(".shelf .tile").length, nodes: document.querySelectorAll("*").length });
      most = 0;
    }
    // Left alone: what nobody shows any more is gone.
    document.querySelector(".nav-item")?.click();
    await sleep(3000);
    const shown = canvases.filter((canvas) => canvas.isConnected).reduce((sum, canvas) => sum + canvas.width * canvas.height * 4, 0);
    return { done: true, browser: navigator.userAgent, kept, screens: count, rounds, made: canvases.length, left: standing(), shown, troubles };
  }
  addEventListener("load", () => run().then(say, (reason) => say({ done: true, failed: String(reason?.stack || reason), troubles })));
})();
