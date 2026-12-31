<script setup lang="ts">
// One screen New screen began and did not finish (model/unfinished.ts): what became of it, going on with it, or starting
// it over. New screen opens with one for each (BoardStep), and shows it again where someone types its name (NameStep),
// in place of the word that another screen has that name. Starting over asks first only when it costs something.
import { computed, nextTick, ref, watch } from "vue";
import { injectInstaller } from "../../composables/useInstaller";
import { t } from "../../i18n";
import { costs, goesOn, standing, type Unfinished } from "../../model/unfinished";
import { useBuildsStore } from "../../stores/builds";
import Icon from "../ui/Icon.vue";

const props = defineProps<{ entry: Unfinished }>();
const install = injectInstaller(), builds = useBuildsStore();
const now = computed(() => standing(props.entry, builds.lineOf(props.entry.file)));
const price = computed(() => costs(props.entry, now.value));
const asking = ref(false);
// The question makes the card taller: its buttons stay in sight above the foot of the page.
const card = ref<HTMLElement | null>(null);
watch(asking, async () => { await nextTick(); card.value?.scrollIntoView?.({ behavior: "smooth", block: "nearest" }); });
async function again() { asking.value = await install.startOver(props.entry, asking.value); }
</script>

<template>
  <section ref="card" class="ob-ask unfinished" :data-file="entry.file" :data-standing="now" :aria-label="entry.friendly">
    <h2><span v-if="now === 'building' || now === 'adding'" class="spin small"></span><Icon v-else name="alert-circle-outline" />{{ t("editor.installer.unfinished.title", { name: entry.friendly }) }}</h2>
    <p>{{ t(`editor.installer.unfinished.${now}`) }}</p>
    <template v-if="asking && now !== 'building'">
      <p v-if="price.keys" class="cost-keys">{{ t("editor.installer.unfinished.cost_keys") }}</p>
      <p v-if="price.override" class="cost-override">{{ t("editor.installer.unfinished.cost_override") }}</p>
      <div class="ob-ask-keys">
        <button type="button" class="btn" @click="asking = false">{{ t("editor.common.cancel") }}</button>
        <button type="button" class="btn danger start-over" :disabled="install.startingOver" @click="again"><span v-if="install.startingOver" class="spin small"></span>{{ t("editor.installer.start_over") }}</button>
      </div>
    </template>
    <div v-else class="ob-ask-keys">
      <button v-if="now === 'building'" type="button" class="btn primary follow" @click="install.followUnfinished(entry)">{{ t("editor.installer.unfinished.follow") }}</button>
      <template v-else>
        <button type="button" class="btn start-over" :disabled="install.startingOver" @click="again">{{ t("editor.installer.start_over") }}</button>
        <button v-if="goesOn(now)" type="button" class="btn primary go-on" :disabled="install.startingOver" @click="install.goOn(entry)">{{ t("editor.sidebar.pending.resume") }}</button>
      </template>
    </div>
  </section>
</template>
