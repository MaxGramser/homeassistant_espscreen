// The welcome tour (docs/PAGES.md, "The welcome"): what the editor shows once to everyone who opens it, so that a screen
// is seen as more than a row of switches. A welcome, one idea per step, and a last step that starts the first screen.
// Each idea is pictures of a 10-inch screen drawn by its own firmware (tools/render/welcome.py and showcase_frames.py
// write them, from made-up entities with every feature Home Assistant gives their kind); its words are
// editor.welcome.ideas.<id> in the translations. Pure: components/WelcomeTour.vue shows it, stores/ui.ts says when.
import albums from "../assets/welcome/albums.webp";
import calendar from "../assets/welcome/calendar.webp";
import climate from "../assets/welcome/climate.webp";
import clocks from "../assets/welcome/clocks.webp";
import controls from "../assets/welcome/controls.webp";
import door from "../assets/welcome/door.webp";
import doorCall from "../assets/welcome/door-call.webp";
import energy from "../assets/welcome/energy.webp";
import events from "../assets/welcome/events.webp";
import home from "../assets/welcome/home.webp";
import map from "../assets/welcome/map.webp";
import meters from "../assets/welcome/meters.webp";
import music from "../assets/welcome/music.webp";
import plugins from "../assets/welcome/plugins.webp";
import vacuum from "../assets/welcome/vacuum.webp";
import weather from "../assets/welcome/weather.webp";

/** One idea: its pictures, the first the screen it is about and any after it smaller beside it. */
export type Idea = { id: string; pictures: readonly string[] };

/** In the order they are shown: the boldest first, the screen's own cards, then what happens to it and what plugins add. */
export const IDEAS: readonly Idea[] = [
  { id: "home", pictures: [home] },
  { id: "door", pictures: [door, doorCall] },
  { id: "energy", pictures: [energy, meters] },
  { id: "music", pictures: [music, albums] },
  { id: "calendar", pictures: [calendar] },
  { id: "vacuum", pictures: [vacuum] },
  { id: "map", pictures: [map] },
  { id: "controls", pictures: [controls] },
  { id: "climate", pictures: [climate] },
  { id: "weather", pictures: [weather] },
  { id: "clocks", pictures: [clocks] },
  { id: "events", pictures: [events] },
  { id: "plugins", pictures: [plugins] },
];

/** The steps: the welcome (0), an idea each, and the last one. */
export const LAST_STEP = IDEAS.length + 1;
export type Step = { kind: "welcome" } | { kind: "idea"; idea: Idea; number: number } | { kind: "end" };

/** What a step number shows, held within the tour. */
export function stepAt(step: number): Step {
  const at = Math.max(0, Math.min(LAST_STEP, Math.round(step)));
  if (at === 0) return { kind: "welcome" };
  if (at === LAST_STEP) return { kind: "end" };
  return { kind: "idea", idea: IDEAS[at - 1]!, number: at };
}

/** The pictures worth fetching before a step is reached: the next step's, so a step never waits for its picture. */
export function picturesAfter(step: number): readonly string[] {
  const next = stepAt(step + 1);
  return next.kind === "idea" ? next.idea.pictures : [];
}
