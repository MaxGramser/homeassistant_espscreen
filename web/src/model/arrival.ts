// How far the files that draw a screen are on their way (wasm/load.ts): the firmware of its tier and the glyphs of its kind
// of glass, some three megabytes the first time a browser asks for them and nothing after that. Told in bytes as they come
// in, so the editor can say how long the first time still takes (stores/first-drawing.ts).
import { reactive } from "vue";

/** Everything asked for since the last time it was all in: what came of it, and all of it. */
export const arrival = reactive({ got: 0, whole: 0 });
let open = 0;

/** A file of `size` bytes that is asked for: told each piece that comes, and when it is there (`done`) or will not come
 * (`lost`: whoever needs it asks again, from the start). */
export function arriving(size: number): { came: (bytes: number) => void; done: () => void; lost: () => void } {
  // What came before is of no more interest once something new is asked for and nothing is on its way.
  if (!open && arrival.got >= arrival.whole) arrival.got = arrival.whole = 0;
  open += 1;
  arrival.whole += size;
  let mine = 0;
  return {
    came(bytes) { const more = Math.min(bytes, size - mine); mine += more; arrival.got += more; },
    done() { arrival.got += size - mine; mine = size; open -= 1; },
    lost() { arrival.got -= mine; arrival.whole -= size; open -= 1; },
  };
}
