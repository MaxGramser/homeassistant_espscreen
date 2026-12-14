// The monitor's pixels to one of the page's, heard once for every picture on the page (CanvasPicture.vue), not once a
// picture: a window moved to another monitor draws them all again.
import { createSharedComposable, useDevicePixelRatio } from "@vueuse/core";

export const useMonitor = createSharedComposable(useDevicePixelRatio);
