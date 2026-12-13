// Whether an element is in sight, and whether it is near it: one observer for every card there is, however many stand on
// the page (the library shows hundreds), instead of one of its own for each. Near is what a scroll reaches next: it is
// drawn ahead, so it stands there when it comes into view.
import { onBeforeUnmount, readonly, ref, watch, type Ref } from "vue";

type Tell = (entry: IntersectionObserverEntry) => void;
// How far outside its scroller a card is near: about three screenfuls of a shelf.
const NEAR = "900px 400px";

function shared(options: () => IntersectionObserverInit) {
  const told = new Map<Element, Tell>();
  let observer: IntersectionObserver | null = null;
  return (element: Element, tell: Tell) => {
    if (typeof IntersectionObserver === "undefined") return () => {};
    observer ??= new IntersectionObserver((entries) => { for (const entry of entries) told.get(entry.target)?.(entry); }, options());
    told.set(element, tell);
    observer.observe(element);
    return () => { told.delete(element); observer?.unobserve(element); if (!told.size) { observer?.disconnect(); observer = null; } };
  };
}
const watchSeen = shared(() => ({}));
// `scrollMargin` reaches outside a scroller in the page; a browser without it draws ahead what is near the window's edge.
const watchNear = shared(() => ({ rootMargin: NEAR, scrollMargin: NEAR }) as IntersectionObserverInit);

export function useSight(element: Readonly<Ref<Element | null | undefined>>) {
  // A browser that cannot say what is in sight shows everything as if it were.
  const blind = typeof IntersectionObserver === "undefined";
  const seen = ref(blind), near = ref(blind);
  let stop = () => {};
  watch(element, (now) => {
    stop();
    stop = () => {};
    if (!now) return;
    const done = [watchSeen(now, (entry) => { seen.value = entry.isIntersecting; }), watchNear(now, (entry) => { near.value = entry.isIntersecting; })];
    stop = () => done.forEach((each) => each());
  }, { immediate: true, flush: "post" });
  onBeforeUnmount(() => stop());
  return { seen: readonly(seen), near: readonly(near) };
}
