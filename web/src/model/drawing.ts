// A plugin's drawing for the editor, made on the add-on's machine (plugins/drawing.py), in words: whether it can be asked
// for, where it waits in the build line, how far it is, and why it did not come. One reading for the tile, its settings
// and the list of builds.
import { t } from "../i18n";
import type { LineBuild } from "../types";

/** What the add-on says of a plugin whose code this preview does not have (api/plugins/drawings). */
export type Undrawn = { key: string; state: "can" | "never" | "failed"; reason?: string | null; again?: boolean; log?: string | null };

const STEPS = ["tools", "code", "build", "check"];

/** What a drawing on its way does now: its turn, or its step. */
export function drawingText(build: Pick<LineBuild, "state" | "place" | "phase">): string {
  if (build.state === "queued") return t("editor.build.waiting_place", Math.max(1, build.place || 1));
  return t(`editor.drawing.step.${STEPS.includes(build.phase || "") ? build.phase : "start"}`);
}

/** What the add-on does first, for a drawing that waits: another drawing, or a screen by the name it has here. */
export function waitsFor(build: Pick<LineBuild, "state" | "after" | "after_draws">, nameOf: (file: string) => string): string {
  if (build.state !== "queued") return "";
  if (build.after_draws) return t("editor.drawing.first_drawing", { name: build.after_draws });
  return build.after ? t("editor.drawing.first_screen", { name: nameOf(build.after) }) : "";
}
