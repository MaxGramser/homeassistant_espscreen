// Installing a screen from the browser (Web Serial): the rules that need no serial port, so the page can ask them
// before it loads the flasher, and the tests can ask them without one. The flasher itself is ./esptool.ts, loaded only
// when someone installs this way.
//
// The route follows ESPHome's own dashboard ("Install → Plug into this computer", github.com/esphome/dashboard,
// see NOTICE): the same requirements (Web Serial in a secure context), the same library (esptool-js by Espressif) and
// the same order: pick the port, connect and read the chip, build, fetch the factory image, write it from address 0.

/** Whether this page can reach a USB port, and if not, why not. */
export type FlashSupport = "ok" | "insecure" | "browser";

/**
 * Web Serial exists only in Chrome and Edge on a computer, and only on a page served over https (or from localhost).
 * Chrome hides `navigator.serial` on a plain http page as well, so an insecure page is named first: there the cure is
 * https, not another browser. ESPHome's dashboard asks the same two questions (supportsWebSerial, allowsWebSerial).
 */
export function flashSupport(win: { isSecureContext?: boolean; navigator?: unknown } = window): FlashSupport {
  if (!win.isSecureContext) return "insecure";
  return win.navigator && "serial" in (win.navigator as object) ? "ok" : "browser";
}

// ESP-IDF's esp_chip_id_t, as an image header carries it, by the name esptool gives the chip (its CHIP_NAME).
export const IMAGE_CHIP_IDS: Record<number, string> = {
  0: "ESP32", 2: "ESP32-S2", 5: "ESP32-C3", 9: "ESP32-S3", 12: "ESP32-C2", 13: "ESP32-C6", 16: "ESP32-H2",
  18: "ESP32-P4", 20: "ESP32-C61", 23: "ESP32-C5",
};
// Where the bootloader sits in a factory image, which starts at flash address 0: 0x1000 on the ESP32 and S2, 0x2000
// on the P4 and C5, 0 on the others (ESP-IDF's CONFIG_BOOTLOADER_OFFSET_IN_FLASH). What comes before it is erased flash
// (0xFF).
const BOOTLOADER_OFFSETS = [0x0, 0x1000, 0x2000];
const BOOTLOADER_AT: Record<string, number> = { "ESP32": 0x1000, "ESP32-S2": 0x1000, "ESP32-P4": 0x2000, "ESP32-C5": 0x2000 };
const IMAGE_MAGIC = 0xe9;
// The partition table, at 0x8000 in every ESP-IDF build ESPHome makes: entries of 32 bytes that start with 0xAA 0x50,
// at most 95 of them in its 3 KB, type 0 for an app.
const TABLE_AT = 0x8000;
const TABLE_ENTRIES = 95;
// esp_app_desc_t, the first thing in an app's first segment: 24 bytes of image header and 8 of segment header before it.
const APP_DESC_AT = 0x20;
const APP_DESC_MAGIC = 0xabcd5432;

const u32 = (data: Uint8Array, at: number) => (data[at] | (data[at + 1] << 8) | (data[at + 2] << 16) | (data[at + 3] << 24)) >>> 0;
const chipAt = (data: Uint8Array, at: number): string | null => IMAGE_CHIP_IDS[data[at + 12] | (data[at + 13] << 8)] ?? null;

/**
 * Where an ESP-IDF image that starts at `at` ends, or null when the file ends first: its segments as their headers count
 * them (byte 1, each with its length at byte 4 of its own header), the checksum that rounds it up to 16 bytes, and the
 * SHA-256 when byte 23 says one is appended (esptool's image layout, elf2image).
 */
function imageEnd(data: Uint8Array, at: number): number | null {
  let pos = at + 24;
  for (let segment = 0; segment < data[at + 1]; segment++) {
    if (pos + 8 > data.length) return null;
    pos += 8 + u32(data, pos + 4);
  }
  pos = (Math.floor(pos / 16) + 1) * 16 + (data[at + 23] === 1 ? 32 : 0);
  return pos <= data.length ? pos : null;
}

/**
 * The chip a factory image was built for, or null when the file is not a whole factory image: the last check before
 * anything is written, and the check on a download before it is saved. A factory image (ESPHome's firmware.factory.bin,
 * esptool merge_bin from address 0) has three things where the flash expects them, and this asks for all three:
 *
 * 1. the bootloader at its chip's own offset, erased flash (0xFF) before it, its header's magic 0xE9 and a chip id
 *    esptool knows (byte 12, little endian), and it ends before the partition table;
 * 2. the partition table at 0x8000, with at least one app in it;
 * 3. the first app (the lowest offset, where a new screen starts) inside the file, whole, at the offset the table gives:
 *    magic 0xE9, the bootloader's chip, ESP-IDF's app description (0xABCD5432) at its start.
 *
 * Measured on every image at hand (ESP32, S3, P4 before and from v3, ESPHome's 4 MB table and the wide one, a maker's
 * full dump of 8 MB): each has the three, and the app ends on the last byte of each ESPHome image. An error message
 * saved as a file, a web page, an app alone (firmware.bin, for updates over Wi-Fi), a cut download and another chip's
 * file (the RP2040's) each lack one.
 */
export function imageChip(data: Uint8Array): string | null {
  const boot = BOOTLOADER_OFFSETS.find((offset) => data.length > offset + 24 && data[offset] === IMAGE_MAGIC);
  if (boot === undefined) return null;
  const chip = chipAt(data, boot);
  if (!chip || (BOOTLOADER_AT[chip] ?? 0) !== boot || data.subarray(0, boot).some((byte) => byte !== 0xff)) return null;
  const bootEnd = imageEnd(data, boot);
  if (bootEnd === null || bootEnd > TABLE_AT) return null;
  const apps: number[] = [];
  for (let entry = TABLE_AT; entry < TABLE_AT + 32 * TABLE_ENTRIES && entry + 32 <= data.length; entry += 32) {
    if (data[entry] !== 0xaa || data[entry + 1] !== 0x50) break;
    if (data[entry + 2] === 0) apps.push(u32(data, entry + 4));
  }
  if (!apps.length) return null;
  const app = Math.min(...apps);
  if (app <= TABLE_AT || data.length < app + APP_DESC_AT + 4 || data[app] !== IMAGE_MAGIC || chipAt(data, app) !== chip) return null;
  if (u32(data, app + APP_DESC_AT) !== APP_DESC_MAGIC) return null;
  return imageEnd(data, app) === null ? null : chip;
}

/** The revisions of a chip a factory image runs on, as ESP-IDF numbers them (major x 100 + minor). */
export type RevisionRange = { min: number; max: number };

/**
 * The range of chip revisions a factory image was built for, from its bootloader's header (min_chip_rev_full at byte
 * 15, max_chip_rev_full at byte 17, both little endian), or null when the file doesn't say. ESP-IDF writes the same pair
 * into every image of one build, and its bootloader refuses a chip outside it: an ESP32-P4 of revision 3 stays black on
 * a firmware built for the earlier silicon (docs/CHIP_REVISIONS.md). So the page compares them before it writes.
 */
export function imageRevisions(data: Uint8Array): RevisionRange | null {
  for (const offset of BOOTLOADER_OFFSETS) {
    if (data.length < offset + 24) break;
    if (data[offset] !== IMAGE_MAGIC) continue;
    const min = data[offset + 15] | (data[offset + 16] << 8);
    const max = data[offset + 17] | (data[offset + 18] << 8);
    return min <= max ? { min, max } : null;
  }
  return null;
}

/** Whether the chip on the cable is one the image runs on; a revision or a range nobody knows lets it through. */
export const revisionFits = (found: number | null, range: RevisionRange | null) =>
  found === null || !range || (found >= range.min && found <= range.max);

/** A revision in esptool's words: 302 -> "v3.2". */
export const revisionText = (full: number) => `v${Math.floor(full / 100)}.${full % 100}`;

/** The revision in a chip description of esptool-js, "ESP32-P4 (revision v3.2)" -> 302; null without "v<major>.<minor>". */
export function revisionOf(description: string): number | null {
  const match = /\(revision v(\d{1,2})\.(\d{1,2})\)/.exec(description || "");
  return match ? Number(match[1]) * 100 + Number(match[2]) : null;
}

/** Whether a chip esptool found fits the chip a screen is built for; an unknown expectation lets any chip through. */
export const chipMatches = (found: string, expected?: string | null) => !expected || found.toUpperCase() === expected.toUpperCase();

/**
 * The percentage written, from esptool-js's report of compressed blocks: the same sum as ESPHome's flashFiles, for
 * one file from address 0. The report at the very end (written === total) is left to the caller's final 100.
 */
export function writtenPercent(written: number, total: number): number | null {
  if (!total || written >= total) return null;
  return Math.max(0, Math.min(99, Math.floor((written / total) * 100)));
}

/** What went wrong, as a key under editor.webflash.errors; the texts say what to do about it. */
export type FlashProblem = "no_port" | "blocked" | "busy" | "connect" | "silent" | "other_chip" | "wrong_chip" | "wrong_image" | "not_image" | "wrong_revision"
  | "disconnected" | "download" | "failed";

/**
 * How long the page waits for the chip on the chosen port, in seconds. A board answers within two or three; esptool-js
 * gives up by itself on a port that answers nothing, but it waits without end on a port that takes no bytes at all
 * (its write has no timeout). Measured on a SenseCAP Indicator, whose one cable shows two ports: on "USB Serial" (the
 * ESP32-S3) the connect took 1.5 s, on "INDICATOR RP2040" it neither answered nor failed in 75 s.
 */
export const CONNECT_SECONDS = 20;

// USB ports that are certainly not an ESP: a board's second chip that shows a port of its own beside the screen's.
// Raspberry Pi's own vendor id (an RP2040 or RP2350 with its stock USB), and Seeed's "INDICATOR RP2040" (2886:0050).
const OTHER_CHIPS: { vendor: number; product?: number }[] = [{ vendor: 0x2e8a }, { vendor: 0x2886, product: 0x0050 }];

/**
 * The USB ids a screen's port can have: Espressif's own (an ESP32-S3 or P4 on its own USB) and the makers of the USB
 * chips boards carry: WCH (CH340, CH343, CH9102, and the two ids some cheap CH340s have in Linux's ch341 driver),
 * Silicon Labs (CP210x), FTDI and Prolific. Every board of boards.yaml was looked up (2026-12-23): each has Espressif's
 * own USB, a WCH chip or both, and a few are said to come with a CP2102. Asked for these, the browser's picker lists
 * no port of anything else: without a filter it also lists every paired Bluetooth headset, on macOS, Windows and Linux
 * alike, and a board's RP2040. Web Serial has no "any USB port", so a board with another chip is not in the list
 * either; for that one there is a key that shows every port (BrowserFlash.vue).
 */
export const SCREEN_PORTS: SerialPortFilter[] = [0x303a, 0x1a86, 0x4348, 0x9986, 0x2184, 0x10c4, 0x0403, 0x067b]
  .map((usbVendorId) => ({ usbVendorId }));

/** Whether a picked port is one of a chip that is no ESP (the USB ids Chrome says of it): nothing is tried on it. */
export function otherChip(info: { usbVendorId?: number; usbProductId?: number } | undefined): boolean {
  return OTHER_CHIPS.some((chip) => info?.usbVendorId === chip.vendor && (chip.product === undefined || info?.usbProductId === chip.product));
}

/** Why the browser's port picker gave no port. */
export function pickProblem(error: unknown): FlashProblem {
  const name = (error as { name?: string } | null)?.name;
  // NotFoundError: the picker was closed without a port, which is also what an empty list (a cable that only
  // charges, a missing driver) ends in. SecurityError: a policy or the site's permissions keep USB ports away.
  if (name === "NotFoundError" || name === "AbortError") return "no_port";
  if (name === "SecurityError") return "blocked";
  return "failed";
}

/** Why connecting to the chosen port failed: the port is someone else's, or the chip didn't answer. */
export function connectProblem(error: unknown): FlashProblem {
  const name = (error as { name?: string } | null)?.name || "";
  const message = String((error as { message?: string } | null)?.message ?? error ?? "");
  // Chrome refuses to open a port another program or tab holds: NetworkError "Failed to open serial port", or
  // InvalidStateError when this page itself still has it open.
  if (name === "NetworkError" || name === "InvalidStateError" || /failed to open serial port|already open/i.test(message)) return "busy";
  return "connect";
}
