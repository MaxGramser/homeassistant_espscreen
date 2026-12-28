// Turns for work that is heavy to do at once: at most a few run together, the rest wait in line. The overview draws each
// screen with a firmware of its own, and a house of thirty screens must not start thirty.
export function turns(most: number) {
  const line: (() => void)[] = [];
  let running = 0;
  const next = () => { while (running < most && line.length) { running += 1; line.shift()!(); } };
  /** Asks for a turn: `start` is called when it comes. The answer gives the turn back, or leaves the line. */
  return (start: () => void): (() => void) => {
    let state: "waiting" | "running" | "done" = "waiting";
    const begin = () => { state = "running"; start(); };
    line.push(begin);
    next();
    return () => {
      if (state === "waiting") line.splice(line.indexOf(begin), 1);
      else if (state === "running") { running -= 1; next(); }
      state = "done";
    };
  };
}

/** A turn as a promise: it resolves with what gives the turn back. */
export function turnOf(line: ReturnType<typeof turns>): Promise<() => void> {
  return new Promise((resolve) => {
    let give: () => void = () => {};
    give = line(() => queueMicrotask(() => resolve(give)));
  });
}

// The pictures every preview asks of the add-on (a camera, a map, a cover) share one short line: a browser keeps a
// handful of connections to one host, and the layout of a tile just put on a page must never wait behind the pictures of
// cards the library offers.
export const pictureLine = turns(3);
