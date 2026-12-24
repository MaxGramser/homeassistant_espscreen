// The screensaver clock's faces (components/smart_display/module_clock_faces.cpp) as a choice: their names, their looks, and
// what each is offered. The editor draws none of them: their pictures are the firmware's (wasm/saver.ts).
import { ofType } from "./catalogue";
/** The faces of the clock library (firmware 0.60.0+, docs/CLOCK_FACES.md) the screensaver shares with the clock tile. */
export const LIBRARY_FACES = ["stack", "ring", "fan", "sun", "dots", "words", "lcd", "wander", "onedot", "pride"] as const;
export type LibraryFace = (typeof LIBRARY_FACES)[number];
export type SaverFaceKind = "digital" | "glass" | "classic" | "bauhaus" | "sky" | LibraryFace;
export type SaverLook = "dark" | "light" | "auto";
export const SAVER_FACES: SaverFaceKind[] = ["digital", "glass", "classic", "bauhaus", ...LIBRARY_FACES];
/** The digital clock on the weather outside (module scene_tiles, docs/SCENES.md), on a screen that draws a sky. */
export const facesOn = (faces: boolean, skies: boolean): SaverFaceKind[] => [...(faces ? SAVER_FACES : (["digital"] as const)), ...(skies ? (["sky"] as const) : [])];
export const isLibraryFace = (kind: string): kind is LibraryFace => (LIBRARY_FACES as readonly string[]).includes(kind);
/** Whether a face of the clock can show its seconds (catalogue/screen.yaml `clock: {seconds}`), by its tile's display or
 * the screensaver's face: the faces with hands, Stack and LCD. */
export const hasSeconds = (kind: string | undefined) => Boolean(kind && ofType("screen")?.clock?.seconds.includes(kind));

/** Whether a face has its minute hand: what the choice says, and where it says nothing, none on e-paper and one on
 * every other glass (the add-on's screen_saver.minute_hand, the firmware's saver_minute_hand_default). */
export const minuteHandOf = (chosen: boolean | null | undefined, paper: boolean) => (typeof chosen === "boolean" ? chosen : !paper);

/** Glass offers twelve numerals only on glass about as wide as it is tall: on long glass they bunch at 12 and 6. */
export const twelveFits = (width: number, height: number) => Math.max(width, height) / Math.min(width, height) <= 1.25;
