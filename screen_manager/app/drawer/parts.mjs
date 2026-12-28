// The parts of a card the editor answers on, in the card's own pixels, from the boxes the firmware gave in its frame
// (web/wasm/firmware_preview.cpp preview_cards): its icon, its name, and a bedside clock's keys by their place. Here and not
// in web/src, since both who cut cards from a frame need it and it is to be written once: the editor (web/src/stores/faces.ts)
// and the app (draw.mjs beside this), which runs no TypeScript.

/** `all`: the cards on the glass, among them a bedside clock's keys. */
export function partsOf(card, all) {
  const box = (area) => {
    if (!area) return undefined;
    const x = Math.max(0, area[0] - card.x), y = Math.max(0, area[1] - card.y);
    const w = Math.min(card.w, area[0] + area[2] - card.x) - x, h = Math.min(card.h, area[1] + area[3] - card.y) - y;
    return w > 0 && h > 0 ? { x, y, w, h } : undefined;
  };
  const keys = all.filter((other) => other.parent === card.i && other.key !== undefined)
    .map((other) => ({ place: other.key, box: box([other.x, other.y, other.w, other.h]) }))
    .filter((key) => key.box).sort((a, b) => a.place - b.place);
  const parts = {}, icon = box(card.icon), name = box(card.name);
  if (icon) parts.icon = icon;
  if (name) parts.name = name;
  if (keys.length) parts.keys = keys;
  return parts;
}
