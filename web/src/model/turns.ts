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
