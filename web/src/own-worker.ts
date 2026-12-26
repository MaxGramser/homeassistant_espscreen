// The editor's own service worker (screen_manager/app/routes/page.py own_worker), for the app's address alone.
// Home Assistant has a worker of its own at the root of its site (over https: the Nabu Casa link, or a local one with a
// certificate), and it passes every request under /api/ on, the editor's too since its page lives under
// /api/hassio_ingress/. Safari does not end a request that goes through a worker when the page gives it up (model/
// within.ts): its connection stays taken until the app answers it, and for good on one that died while the Mac slept.
// A browser keeps six connections to one host, for Home Assistant and every tab of it together, so after a few of them
// nothing loaded any more, not even the editor itself when one came back to it ("Fetch is aborted"). Measured in WebKit
// on 2026-12-17: four reads given up held four connections, a second round held the page for good; with this worker in
// place, the same took none.
// The narrowest worker is the one that serves a page, and this one answers nothing itself: it has no fetch handler, so the
// browser sends the editor's requests on its own, as it does without any worker. It claims the page that registered it
// at once, so the page that is open now goes without Home Assistant's worker from that moment on.

/** Registers the editor's own worker for the address the page lives at; nothing where a browser has no workers (plain
 * http to an address other than this machine). */
export function standApart(where: Pick<Navigator, "serviceWorker"> | undefined = typeof navigator === "undefined" ? undefined : navigator,
  secure = typeof window !== "undefined" && window.isSecureContext) {
  if (!secure || !where?.serviceWorker) return;
  where.serviceWorker.register("sw.js", { scope: "./" }).catch((e) => console.warn(`own-worker: not registered: ${e}`));
}
