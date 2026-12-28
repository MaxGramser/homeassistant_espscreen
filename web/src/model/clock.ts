// The clock at one moment, as the screens write it in their language: the time and the date of
// the top bar and the screensaver. Every place that writes one takes its sample of the editor's one clock (the store's
// now), so they all show the same minute. A clock on a card is the firmware's own drawing.
import { clockText, dateText } from "./topbar";

/** `time`: as the top bar writes it, "19:05", or "7:05 PM" on a 12-hour clock; `date`: the top bar's, "Sa 10 Oct". */
export function clockSample(at: number | Date, clock24: boolean, locale = "en") {
  const now = new Date(at);
  return { time: clockText(clock24, now, locale), date: dateText(now, locale) };
}
