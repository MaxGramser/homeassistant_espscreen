// The add-on's answers: what a failed request says to the person using the page.
import { afterEach, describe, expect, it, vi } from "vitest";
import { getJson, outNow, READ_WAIT, send } from "../src/api";
import { noAnswer, within } from "../src/model/within";

const answer = (status: number, body: string, type = "application/json") =>
  vi.stubGlobal("fetch", vi.fn(async () => new Response(body, { status, headers: { "Content-Type": type } })));

afterEach(() => { vi.unstubAllGlobals(); vi.useRealTimers(); vi.restoreAllMocks(); });

describe("api", () => {
  it("shows the add-on's own sentence for any failed answer with a JSON error (app 0.2.78)", async () => {
    answer(400, JSON.stringify({ error: "Home Assistant refused light.turn_on: the entity is unavailable." }));
    await expect(send("screens/x", "PUT", {})).rejects.toThrow("Home Assistant refused light.turn_on: the entity is unavailable.");
    answer(503, JSON.stringify({ error: "Home Assistant didn't answer in time. Try again in a moment." }));
    await expect(getJson("capabilities?entity=light.a")).rejects.toThrow("Home Assistant didn't answer in time. Try again in a moment.");
    answer(502, JSON.stringify({ error: "Bad gateway from Home Assistant." }));
    await expect(getJson("states")).rejects.toThrow("Bad gateway from Home Assistant.");
  });
  it("keeps the general sentence for an answer that isn't JSON or has no error in it", async () => {
    const general = "That didn't work. Refresh the page and try again.";
    answer(502, "<html><body>502 Bad Gateway</body></html>", "text/html");
    await expect(getJson("inventory")).rejects.toThrow(general);
    answer(500, JSON.stringify({ detail: "nope" }));
    await expect(getJson("inventory")).rejects.toThrow(general);
    answer(500, JSON.stringify({ error: "" }));
    await expect(getJson("inventory")).rejects.toThrow(general);
  });
  it("gives a read up when it is not answered in its time, and ends the request with it", async () => {
    vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
    let ended = 0;
    vi.stubGlobal("fetch", vi.fn((_url: string, options: RequestInit) => new Promise(() => { options.signal!.addEventListener("abort", () => { ended += 1; }); })));
    const whole = getJson("inventory").then(() => "answered", (error: Error) => error.name);
    // A wait of its own, for what a card stands waiting on.
    const quick = getJson("capabilities?entity=light.a", 6000).then(() => "answered", (error: Error) => error.name);
    await vi.advanceTimersByTimeAsync(6000);
    expect([await quick, ended]).toEqual(["AbortError", 1]);
    await vi.advanceTimersByTimeAsync(READ_WAIT - 6001);
    expect(ended).toBe(1);
    await vi.advanceTimersByTimeAsync(1);
    expect([await whole, ended]).toEqual(["AbortError", 2]);
  });
  it("says in its own words that a request was given up, where a browser says its own, and what was out with it", async () => {
    vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout", "performance"] });
    const warned = vi.spyOn(console, "warn").mockImplementation(() => {});
    // Safari ends a request with its own sentence, whatever reason it was ended for.
    vi.stubGlobal("fetch", vi.fn((_url: string, options: RequestInit) => new Promise((_resolve, reject) => {
      options.signal?.addEventListener("abort", () => reject(new TypeError("Fetch is aborted")));
    })));
    const wait = within(20000);
    const layout = send("firmware-preview", "POST", {}, { signal: wait.signal }).then(() => "answered", (error: Error) => error.message);
    void getJson("states?entities=light.a", 60000).catch(() => {});
    expect(outNow()).toBe("firmware-preview 0 s, states 0 s");
    await vi.advanceTimersByTimeAsync(20000);
    expect(await layout).toBe(noAnswer().message);
    expect(warned).toHaveBeenCalledWith("api: firmware-preview was given up after 20 s; out with it: states 20 s");
    expect(outNow()).toBe("states 20 s");
    await vi.advanceTimersByTimeAsync(40000);
    expect(outNow()).toBe("");
  });
  it("sends relative URLs with the CSRF header and reads an empty answer as null", async () => {
    answer(200, "");
    expect(await send("screens/x/identify", "POST")).toBeNull();
    const call = (fetch as unknown as ReturnType<typeof vi.fn>).mock.calls[0];
    expect(call[0]).toBe("api/screens/x/identify");
    expect(call[1].headers).toHaveProperty("X-Screen-CSRF");
  });
});
