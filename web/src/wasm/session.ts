// A conversation with a preview's firmware in the protocol a screen speaks (page_protocol.h): a hello opens it, every
// message after it carries the session, its number in line and the revision of the layout it belongs to.
import { t } from "../i18n";
import type { FirmwarePreviewModule } from "./firmware_preview.js";

export type Packet = Record<string, unknown>;
/** A screen's settings for its preview, without the one its layout brings along: the app writes every screen's time one way
 * (Settings, Language & region), and says so with the pages. */
export const settingsOf = (values: Record<string, unknown> | undefined): Record<string, unknown> => { const { clock_24h: _clock, ...own } = values ?? {}; return own; };
const receive = (module: FirmwarePreviewModule, packet: Packet): string => module.ccall("preview_receive", "string", ["string"], [JSON.stringify({ ...packet, v: 2 })]);

export function openSession(module: FirmwarePreviewModule) {
  const request = [...crypto.getRandomValues(new Uint8Array(8))].map((byte) => byte.toString(16).padStart(2, "0")).join("");
  const answer = receive(module, { op: "hello", request, features: ["pictures", "words_shade"] });
  if (!/^Session:[0-9a-f]{16}$/.test(answer)) throw new Error(t("editor.preview.packet_error", { message: answer }));
  const id = answer.slice(8);
  let sequence = 0;
  return {
    id,
    /** Hands the firmware one message; one it does not take is an error that says what it answered. */
    deliver(packet: Packet, revision: string) {
      const status = receive(module, { ...packet, session: id, seq: ++sequence, rev: revision });
      if (status !== "Synced" && status !== "Loading tiles") throw new Error(t("editor.preview.packet_error", { message: status }));
    },
  };
}
export type Session = ReturnType<typeof openSession>;
