// The room canvases take, given back the moment nobody needs it.
//
// A canvas nobody refers to any more still has its pixels until the browser clears up, and Safari takes its time: it
// counts them against a fixed room for all canvases of a page (384 MB on an iPhone), and once that is full it draws in
// none at all, without clearing up first (WebKit bug 195325, whose own advice is to make a canvas nothing wide before
// letting go of it). The editor makes thousands, one for each card that comes near: one round along four screens left
// 362 MB behind with 0.7 MB in sight (2026-12-14).
//
// So whoever made a canvas lets go of it here (`letGo`) instead of only forgetting it, and whoever shows one that another
// made says so (`hold`). A canvas is emptied when its maker let go of it, nobody holds it and it stands on the page no
// longer: a moment later, so one that passes from hand to hand, or fades out, is never seen empty.
const holders = new WeakMap<HTMLCanvasElement, number>();
const leaving = new Set<HTMLCanvasElement>();
const PAUSE = 200;
let sweep: ReturnType<typeof setTimeout> | undefined;

function clearUp() {
  sweep = undefined;
  for (const canvas of leaving) {
    if (holders.has(canvas) || canvas.isConnected) continue;
    canvas.width = canvas.height = 0;
    leaving.delete(canvas);
  }
  // One that is held is looked at again when it is given back; one that still stands on the page is fading out.
  if ([...leaving].some((canvas) => !holders.has(canvas))) soon();
}
const soon = () => { sweep ??= setTimeout(clearUp, PAUSE); };

/** Its maker needs it no longer, nor will draw in it again. */
export function letGo(canvas: HTMLCanvasElement | null | undefined) {
  if (!canvas) return;
  leaving.add(canvas);
  if (!holders.has(canvas)) soon();
}
/** It is shown, or read, until the answer is called. */
export function hold(canvas: HTMLCanvasElement): () => void {
  holders.set(canvas, (holders.get(canvas) ?? 0) + 1);
  let held = true;
  return () => {
    if (!held) return;
    held = false;
    const left = holders.get(canvas)! - 1;
    if (left) { holders.set(canvas, left); return; }
    holders.delete(canvas);
    if (leaving.has(canvas)) soon();
  };
}
