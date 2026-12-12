<script setup lang="ts">
// A screen whose card cannot be shown, and what to do about it: nothing in the slot, a card that cannot be read, a
// firmware that is too old, a screen that is away before it said anything. One drawing, one sentence, at most one key.
import { computed } from "vue";
import { t } from "../../i18n";
import { useBuildsStore } from "../../stores/builds";
import { useStorageStore } from "../../stores/storage";
import Icon from "../ui/Icon.vue";

const storage = useStorageStore();
const builds = useBuildsStore();
const screen = computed(() => storage.screen!);
const kind = computed(() => {
  if (!storage.slot?.ready) return "update";
  if (!storage.slot.layout) return "layout";
  if (!storage.online) return "offline";
  const state = storage.card?.state;
  return state === "unreadable" ? "unreadable" : state === "empty" ? "empty" : "starting";
});
const building = computed(() => Boolean(builds.buildOf(screen.value)));
const says = (part: string) => t(`editor.storage.invite.${kind.value}.${part}`, { screen: screen.value.name, version: screen.value.update?.target ?? "" });
</script>

<template>
  <div class="set-column">
    <section class="invite" :id="`storage-${kind}`">
      <svg viewBox="0 0 300 168" aria-hidden="true">
        <rect x="40" y="4" width="220" height="112" rx="12" fill="var(--device-frame)" stroke="var(--line-strong)" />
        <rect x="50" y="13" width="200" height="90" rx="5" fill="var(--mini-glass)" />
        <template v-for="c in 3" :key="c"><rect v-for="r in 2" :key="r" :x="57 + (c - 1) * 63" :y="20 + (r - 1) * 39" width="59" height="35" rx="5" fill="var(--mini-tile)" /></template>
        <circle cx="69" cy="32" r="5" fill="var(--tile-amber)" /><circle cx="132" cy="32" r="5" fill="var(--tile-blue)" />
        <circle cx="195" cy="71" r="5" fill="var(--tile-green)" /><circle cx="69" cy="71" r="5" fill="var(--tile-purple)" />
        <clipPath id="storage-slot"><rect x="0" y="116" width="300" height="80" /></clipPath>
        <g clip-path="url(#storage-slot)"><g class="card" :class="{ slides: kind === 'empty' }">
          <path d="M130 92h34l6 8v36a4 4 0 0 1-4 4h-36a4 4 0 0 1-4-4V96a4 4 0 0 1 4-4Z" :fill="kind === 'unreadable' ? 'var(--danger)' : 'var(--tone-violet)'" />
          <rect x="132" y="124" width="32" height="3" rx="1.5" fill="#fff" opacity="0.85" /><rect x="132" y="130" width="20" height="2.5" rx="1.2" fill="#fff" opacity="0.5" />
        </g></g>
        <rect x="122" y="112" width="52" height="4" rx="2" fill="#000" opacity="0.55" />
      </svg>
      <h2>{{ says("title") }}</h2>
      <p>{{ says("text") }}</p>
      <span v-if="kind === 'empty' || kind === 'starting'" class="wait" role="status"><span class="spin"></span>{{ t(`editor.storage.invite.${kind}.wait`) }}</span>
      <button v-if="kind === 'update'" id="storage-update" type="button" class="btn primary" :disabled="building || !screen.online || !screen.update?.profile || !screen.update?.host" @click="builds.startUpdate(screen)">
        <span v-if="building" class="spin small"></span><Icon v-else name="update" />{{ t("editor.screen_view.menu.update") }}
      </button>
    </section>
  </div>
</template>

<style scoped>
.invite { display: grid; justify-items: center; gap: 10px; padding: 34px 22px 36px; text-align: center; background: var(--surface); border: 1px solid var(--line); border-radius: 14px; }
.invite svg { width: min(100%, 300px); height: auto; }
.invite h2 { margin-top: 8px; font-size: 20px; }
.invite p { max-width: 46ch; font-size: 14px; line-height: 1.5; color: var(--ink-2); }
.invite .btn { margin-top: 8px; padding: 9px 16px; font-size: 13.5px; }
.wait { display: inline-flex; align-items: center; gap: 8px; margin-top: 4px; color: var(--muted); font-size: 13px; }
.card { transform: translateY(8px); }
.slides { animation: slides 3.2s ease-in-out infinite; }
@keyframes slides { 0%, 20%, 100% { transform: translateY(34px); } 60%, 85% { transform: translateY(0); } }
.app.phone .invite .btn { min-height: 44px; }
@media (prefers-reduced-motion: reduce) { .slides { animation: none; } }
</style>
