<script setup lang="ts">
// The welcome tour (docs/PAGES.md, "The welcome"): a window over the page (Reka UI's Dialog) with a 10-inch screen on the
// left and its words on the right. The welcome, one idea per step (model/welcome.ts), and a last step that starts the
// first screen or, with screens already, the editor. Back and Next, the dots and the arrow keys walk through it; the
// welcome's chips jump to an idea. On a phone it is a sheet from the bottom with the screen above its words.
// stores/ui.ts says when it is open; App.vue opens it once by itself.
import { DialogClose, DialogContent, DialogDescription, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from "reka-ui";
import { computed, ref, watch } from "vue";
import { t } from "../i18n";
import { IDEAS, LAST_STEP, picturesAfter, stepAt } from "../model/welcome";
import { router } from "../router";
import { useInventoryStore } from "../stores/inventory";
import { useUiStore } from "../stores/ui";
import Icon from "./ui/Icon.vue";

const ui = useUiStore();
const inv = useInventoryStore();
const step = ref(0);
const shown = computed(() => stepAt(step.value));
const go = (to: number) => { step.value = Math.max(0, Math.min(LAST_STEP, to)); };
// Every time it opens it starts at the welcome.
watch(() => ui.welcomeOpen, (open) => { if (open) step.value = 0; });
// The next step's pictures are fetched while this one is read, so a step never waits for its screen.
watch([step, () => ui.welcomeOpen], () => {
  if (!ui.welcomeOpen) return;
  for (const src of picturesAfter(step.value)) new Image().src = src;
}, { immediate: true });

const idea = computed(() => (shown.value.kind === "idea" ? shown.value.idea : null));
const words = (key: string) => t(`editor.welcome.ideas.${idea.value?.id}.${key}`);
// The last step offers the first screen to a house without one; with screens it goes back to them.
const firstScreen = computed(() => !inv.inventory.screens.some((screen) => !screen.virtual));
// The end's pictures: four of the ideas, side by side.
const collage = ["music", "controls", "map", "energy"].map((id) => IDEAS.find((each) => each.id === id)!);

function close() { ui.welcomeOpen = false; }
function newScreen() { close(); void ui.go("#new-screen"); }
// New screen in its other way, a screen that lives in this browser (InstallerView.vue reads the address's `try`).
function tryPreview() { close(); void router.push({ name: "new-screen", query: { try: "preview" } }); }
function onKey(event: KeyboardEvent) {
  if (event.key === "ArrowRight") { event.preventDefault(); go(step.value + 1); }
  else if (event.key === "ArrowLeft") { event.preventDefault(); go(step.value - 1); }
}
</script>

<template>
  <DialogRoot :open="ui.welcomeOpen" @update:open="(open: boolean) => (ui.welcomeOpen = open)">
    <DialogPortal>
      <DialogOverlay class="welcome-dim" />
      <DialogContent class="welcome" :data-step="shown.kind" @keydown="onKey">
        <div class="welcome-stage">
          <template v-if="shown.kind === 'end'">
            <div class="welcome-collage">
              <img v-for="item in collage" :key="item.id" class="welcome-mini" :src="item.pictures[0]" alt="" width="1280" height="800" />
            </div>
          </template>
          <template v-else>
            <figure :key="idea?.id ?? 'welcome'" class="welcome-screen" :class="{ 'with-insets': (idea?.pictures.length ?? 0) > 1 }">
              <img :src="(idea ?? IDEAS[0]!).pictures[0]" :alt="idea ? words('title') : t('editor.welcome.ideas.energy.title')" width="1280" height="800" />
            </figure>
            <figure v-for="(src, n) in idea?.pictures.slice(1) ?? []" :key="src" class="welcome-inset" :class="`welcome-inset-${n}`">
              <img :src="src" alt="" width="1280" height="800" />
            </figure>
            <span v-if="shown.kind === 'welcome'" class="welcome-drawn"><i aria-hidden="true"></i>{{ t("editor.welcome.drawn") }}</span>
          </template>
        </div>

        <div class="welcome-side">
          <header class="welcome-head">
            <span>{{ shown.kind === "idea" ? t("editor.welcome.counter", { n: shown.number, total: IDEAS.length }) : shown.kind === "welcome" ? t("editor.welcome.eyebrow") : "" }}</span>
            <DialogClose class="welcome-close" :aria-label="t('editor.common.close')"><Icon name="close" /></DialogClose>
          </header>

          <div v-if="shown.kind === 'welcome'" class="welcome-words">
            <DialogTitle as="h1">{{ t("editor.welcome.title") }}</DialogTitle>
            <DialogDescription>{{ t("editor.welcome.text", { count: IDEAS.length }) }}</DialogDescription>
            <div class="welcome-chips">
              <button v-for="(each, n) in IDEAS" :key="each.id" type="button" class="welcome-chip" @click="go(n + 1)">{{ t(`editor.welcome.ideas.${each.id}.label`) }}</button>
            </div>
          </div>

          <div v-else-if="idea" :key="idea.id" class="welcome-words welcome-idea">
            <span class="welcome-label">{{ words("label") }}</span>
            <DialogTitle as="h2">{{ words("title") }}</DialogTitle>
            <DialogDescription>{{ words("text") }}</DialogDescription>
            <p class="welcome-needs">{{ words("needs") }}</p>
          </div>

          <div v-else class="welcome-words">
            <DialogTitle as="h2">{{ t("editor.welcome.end.title") }}</DialogTitle>
            <DialogDescription>{{ firstScreen ? t("editor.welcome.end.text_first") : t("editor.welcome.end.text") }}</DialogDescription>
            <div class="welcome-ways">
              <template v-if="firstScreen">
                <button type="button" class="btn primary" id="welcome-first" @click="newScreen">{{ t("editor.welcome.end.first") }}</button>
                <button type="button" class="btn quiet" id="welcome-preview" @click="tryPreview">{{ t("editor.welcome.end.preview") }}</button>
              </template>
              <button v-else type="button" class="btn primary" id="welcome-start" @click="close">{{ t("editor.welcome.end.start") }}</button>
            </div>
            <p class="welcome-needs">{{ t("editor.welcome.end.again") }}</p>
          </div>

          <div class="welcome-spacer"></div>
          <nav class="welcome-dots" :aria-label="t('editor.welcome.steps')">
            <button v-for="n in LAST_STEP + 1" :key="n" type="button" class="welcome-dot" :class="{ on: n - 1 === step, done: n - 1 < step }"
              :aria-label="t('editor.welcome.step', { n })" :aria-current="n - 1 === step ? 'step' : undefined" @click="go(n - 1)"></button>
          </nav>
          <footer class="welcome-foot">
            <template v-if="shown.kind === 'welcome'">
              <button type="button" class="btn primary" id="welcome-show" @click="go(1)">{{ t("editor.welcome.show") }}</button>
              <button type="button" class="btn ghost" id="welcome-skip" @click="close">{{ t("editor.welcome.skip") }}</button>
            </template>
            <template v-else>
              <button type="button" class="btn quiet" id="welcome-back" @click="go(step - 1)">{{ t("editor.welcome.back") }}</button>
              <span class="welcome-spacer"></span>
              <button v-if="shown.kind === 'idea'" type="button" class="btn primary" id="welcome-next" @click="go(step + 1)">{{ t("editor.welcome.next") }}</button>
            </template>
          </footer>
        </div>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>

<style scoped>
/* Above the page and the palette, below what opens from it, as UiWizard (70 to 75). */
.welcome-dim { position: fixed; inset: 0; z-index: 74; background: var(--dim); animation: welcome-fade 0.16s ease-out; }
.welcome { position: fixed; z-index: 75; left: 50%; top: 50%; translate: -50% -50%; width: min(1120px, calc(100vw - 48px)); height: min(720px, calc(100vh - 48px));
  display: grid; grid-template-columns: minmax(0, 1.55fr) minmax(300px, 1fr); background: var(--surface); color: var(--ink); border: 1px solid var(--line);
  border-radius: 18px; box-shadow: var(--pop-shadow); overflow: hidden; animation: welcome-in 0.18s ease-out; }
.welcome:focus { outline: none; }

/* The screen, on a ground of its own in both looks: the pictures are of a screen in its light look. */
.welcome-stage { position: relative; display: grid; place-items: center; padding: 32px; background: linear-gradient(160deg, #eef1f6, #e1e5ec); min-width: 0; }
.welcome-screen, .welcome-inset { margin: 0; padding: 1.8%; border-radius: 22px; background: #16181d; box-shadow: 0 18px 40px rgba(20, 24, 40, 0.28); line-height: 0; }
.welcome-screen { width: min(100%, 640px); animation: welcome-screen 0.26s ease-out; }
.welcome-screen img, .welcome-inset img { width: 100%; height: auto; border-radius: 10px; }
/* An idea's other pictures: smaller screens over the lower left of the first, which steps up and to the right for them
   (its keys, at its right, stay in sight). */
.welcome-screen.with-insets { width: min(88%, 600px); translate: 6% -7%; }
.welcome-inset { position: absolute; width: 34%; padding: 1.2%; border-radius: 14px; animation: welcome-screen 0.32s ease-out; }
.welcome-inset img { border-radius: 6px; }
.welcome-inset-0 { left: 4%; bottom: 6%; }
.welcome-inset-1 { right: 4%; bottom: 6%; }
.welcome-drawn { position: absolute; left: 32px; bottom: 24px; display: flex; align-items: center; gap: 7px; font-size: 12px; color: #505155; }
.welcome-drawn i { width: 7px; height: 7px; border-radius: 50%; background: #2f9e44; }
.welcome-collage { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 16px; width: min(100%, 640px); }
.welcome-mini { width: 100%; height: auto; border-radius: 12px; border: 6px solid #16181d; box-sizing: border-box; box-shadow: 0 10px 24px rgba(20, 24, 40, 0.2); }

.welcome-side { display: flex; flex-direction: column; padding: 24px 28px 24px; min-width: 0; overflow-y: auto; }
.welcome-head { display: flex; align-items: center; justify-content: space-between; gap: 12px; min-height: 32px; font-size: 13px; color: var(--muted); }
.welcome[data-step="welcome"] .welcome-head > span { color: var(--accent); font-weight: 600; }
.welcome-close { display: grid; place-items: center; width: 32px; height: 32px; border-radius: 50%; border: 0; background: transparent; color: var(--muted); cursor: pointer; font-size: 18px; flex: none; }
.welcome-close:hover { background: var(--surface-2); }
.welcome-words { display: flex; flex-direction: column; margin-top: 24px; }
.welcome-words h1 { margin: 0; font-size: 29px; line-height: 1.18; font-weight: 650; letter-spacing: -0.01em; text-wrap: balance; }
.welcome-words h2 { margin: 8px 0 0; font-size: 27px; line-height: 1.2; font-weight: 650; letter-spacing: -0.01em; text-wrap: balance; }
.welcome-words p { margin: 14px 0 0; font-size: 15px; line-height: 1.55; color: var(--ink-2); }
.welcome-idea { animation: welcome-words 0.22s ease-out; }
.welcome-label { font-size: 13px; font-weight: 600; color: var(--accent); }
.welcome-words .welcome-needs { margin-top: 16px; font-size: 12.5px; line-height: 1.5; color: var(--muted); }
.welcome-chips { display: flex; flex-wrap: wrap; gap: 6px; margin-top: 20px; }
.welcome-chip { padding: 6px 11px; border-radius: 99px; border: 0; background: var(--surface-2); color: var(--ink); font: inherit; font-size: 12.5px; cursor: pointer; }
.welcome-chip:hover { background: var(--accent-soft); color: var(--accent); }
.welcome-ways { display: flex; flex-direction: column; gap: 10px; margin-top: 24px; }
.welcome-ways .btn, .welcome-foot .btn { min-height: 44px; padding: 0 20px; font-size: 14.5px; border-radius: 10px; }
.welcome-spacer { flex: 1; }
.welcome-dots { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; margin: 18px 0 16px; }
.welcome-dot { width: 7px; height: 7px; padding: 0; border: 0; border-radius: 4px; background: var(--line-strong); cursor: pointer; transition: width 0.2s ease, background 0.2s ease; }
.welcome-dot.done { background: color-mix(in srgb, var(--accent) 40%, var(--surface)); }
.welcome-dot.on { width: 20px; background: var(--accent); }
.welcome-foot { display: flex; align-items: center; gap: 10px; }

@keyframes welcome-fade { from { opacity: 0; } }
@keyframes welcome-in { from { opacity: 0; scale: 0.97; } }
@keyframes welcome-screen { from { opacity: 0; transform: translateY(6px) scale(0.99); } }
@keyframes welcome-words { from { opacity: 0; transform: translateX(6px); } }

/* A narrow window: the screen above its words. A phone: a sheet from the bottom, as the editor's other sheets. */
@media (max-width: 860px) {
  .welcome { grid-template-columns: 1fr; grid-template-rows: auto 1fr; }
  .welcome-stage { padding: 20px 20px 16px; }
  .welcome-drawn { display: none; }
}
@media (max-width: 640px) {
  .welcome { top: auto; bottom: 0; translate: -50% 0; width: 100vw; height: 92vh; border-radius: 18px 18px 0 0; }
  .welcome-stage { padding: 16px 16px 12px; margin: 0 12px; margin-top: 44px; border-radius: 16px; }
  .welcome-side { padding: 0 20px calc(20px + env(safe-area-inset-bottom)); }
  .welcome-head { position: absolute; top: 6px; left: 20px; right: 12px; }
  .welcome-words { margin-top: 18px; }
  .welcome-words h1 { font-size: 24px; }
  .welcome-words h2 { font-size: 23px; }
  .welcome-foot .btn.primary { flex: 1; }
  .welcome-dots { justify-content: center; }
}
@media (prefers-reduced-motion: reduce) {
  .welcome, .welcome-dim, .welcome-screen, .welcome-inset, .welcome-idea { animation: none; }
}
</style>
