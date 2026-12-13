// The editor's pictures kept in the app for every browser (src/model/shared-faces.ts). The app's side is
// tests/test_face_store.py, which holds its name() to the same numbers.
import { beforeEach, describe, expect, it, vi } from "vitest";

vi.mock("../src/api", () => ({ send: vi.fn() }));

import { send } from "../src/api";
import type { KeptFace } from "../src/model/face-cache";
import { faceName, forgetShared, shareable, shareFace, sharedFaces, sharedNames, showsCamera } from "../src/model/shared-faces";

const GLASS = "text.hall:480x480:2x3:170:light:en";
const keyOf = (entity: string) => JSON.stringify([GLASS, "firmware:abc", entity, 1, 1, false, "", {}]);
const kept = (entity: string, size = 4): KeptFace => ({ key: keyOf(entity), glass: GLASS, blob: new Blob([new Uint8Array(size)], { type: "image/png" }), width: 218, height: 118, columns: 1, rows: 1, at: 1, parts: {} });
const calls = (path: string) => vi.mocked(send).mock.calls.filter(([to]) => to === path);
// A picture is read with a FileReader, which answers in a turn of its own: the page at rest, and those turns after it.
const atRest = async () => { await vi.advanceTimersByTimeAsync(3000); for (let turn = 0; turn < 60; turn += 1) await new Promise((done) => setImmediate(done)); };
const textOf = (blob: Blob) => new Promise<string>((resolve) => { const reader = new FileReader(); reader.onload = () => resolve(String(reader.result)); reader.readAsText(blob); });

beforeEach(() => {
  vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
  vi.clearAllMocks();
  forgetShared();
});

describe("a picture's name", () => {
  it("is the one the app works out", () => {
    expect(faceName("")).toBe("811c9dc59747b28c");
    expect(faceName("abc")).toBe("1a47e90bf9ad166d");
    expect(faceName("Küche ☀")).toBe("f076ff5332d44878");
  });
});

describe("the firmware's word in a key", () => {
  it("is the name of its file, the same from every address the app is opened at", async () => {
    const { firmwareMark } = await vi.importActual<typeof import("../src/wasm/load")>("../src/wasm/load");
    const name = "firmware_preview-Brd7uOkT.bin";
    expect(firmwareMark(`http://homeassistant.local:8123/api/hassio_ingress/abc123/assets/${name}`)).toBe(name);
    expect(firmwareMark(`https://example.ui.nabu.casa/api/hassio_ingress/xyz789/assets/${name}?v=2`)).toBe(name);
    expect(firmwareMark(`/assets/${name}`)).toBe(name);
  });
});

describe("what may leave the browser", () => {
  it("is a tile's card or an overview picture, never a camera's, an image's or a draft's page", () => {
    expect(shareable(keyOf("light.lamp"))).toBe(true);
    expect(shareable(keyOf("media_player.tv"))).toBe(true);
    expect(shareable(JSON.stringify(["overview", "text.hall", "guition", 480, 480, 2, 3, null, false, "abcd1234"]))).toBe(true);
    expect(shareable(keyOf("camera.door"))).toBe(false);
    expect(shareable(keyOf("image.map"))).toBe(false);
    expect(shareable(JSON.stringify([GLASS, "page", "p1"]))).toBe(false);
    expect(shareable("no json")).toBe(false);
    // Nor a card that shows a camera another way: a plugin's tile of one, an option that names one.
    expect(shareable(JSON.stringify([GLASS, "frame@1.0.0#abc", "plugin:frame.photo", 2, 2, false, "", { plugin: { entity: "camera.door" } }]))).toBe(false);
    expect(shareable(JSON.stringify([GLASS, "firmware:abc", "screen.button", 1, 1, false, "", { button: { picture: "image.garden" } }]))).toBe(false);
    expect(shareable(JSON.stringify([GLASS, "firmware:abc", "light.camera_lamp", 1, 1, false, "camera.", {}]))).toBe(true);
    // A page of the overview: any tile on it that names one.
    const page = (entityId: string) => ({ id: "p", tiles: [{ id: "t", content: { kind: "entity", entityId }, options: {} }] });
    expect([showsCamera(page("camera.door")), showsCamera(page("image.s8")), showsCamera(page("light.cameralamp"))]).toEqual([true, true, false]);
    expect(showsCamera({ id: "p", tiles: [{ id: "t", content: { kind: "plugin", pluginId: "frame", entityId: "camera.door" } }] })).toBe(true);
  });
});

describe("asking the app", () => {
  it("asks once a visit what it keeps for a glass, and takes an app that does not answer as one that keeps nothing", async () => {
    vi.mocked(send).mockResolvedValueOnce({ have: ["aa", "bb"] });
    expect([...(await sharedNames(GLASS))]).toEqual(["aa", "bb"]);
    await sharedNames(GLASS);
    expect(calls("faces/look")).toHaveLength(1);
    expect(calls("faces/look")[0]![2]).toEqual({ glass: GLASS });
    vi.mocked(send).mockRejectedValueOnce(new Error("404"));
    expect((await sharedNames("another")).size).toBe(0);
  });

  it("gets pictures in questions of sixty keys, each as a picture this browser can keep", async () => {
    const keys = Array.from({ length: 130 }, (_, i) => keyOf(`light.l${i}`));
    vi.mocked(send).mockImplementation(async (_path, _method, body: any) => ({ faces: body.keys.slice(0, 1).map((key: string) => ({ key, width: 218, height: 118, columns: 1, rows: 1, parts: {}, png: btoa("png!") })) }));
    const found = await sharedFaces(GLASS, keys);
    expect(calls("faces/look").map(([, , body]) => (body as any).keys.length)).toEqual([60, 60, 10]);
    expect(found.map((face) => face.key)).toEqual([keys[0], keys[60], keys[120]]);
    expect(found[0]).toMatchObject({ glass: GLASS, width: 218, height: 118, columns: 1, rows: 1 });
    expect(await textOf(found[0]!.blob)).toBe("png!");
    // An app that does not answer: nothing found, and the editor draws.
    vi.mocked(send).mockRejectedValue(new Error("gone"));
    expect(await sharedFaces(GLASS, keys.slice(0, 2))).toEqual([]);
  });
});

describe("handing pictures to the app", () => {
  it("sends what the app does not have, a few at a time once the page is at rest, and never a camera's card", async () => {
    vi.mocked(send).mockImplementation(async (path, _method, body: any) => (path === "faces/look" ? { have: [faceName(keyOf("light.known"))] } : { kept: body.faces.length }));
    await shareFace(kept("light.known"));
    await shareFace(kept("camera.door"));
    await shareFace(kept("light.a"));
    await shareFace(kept("light.b"));
    expect(calls("faces/keep")).toHaveLength(0);
    await atRest();
    expect(calls("faces/keep")).toHaveLength(1);
    const body = calls("faces/keep")[0]![2] as any;
    expect(body.glass).toBe(GLASS);
    expect(body.faces.map((face: any) => face.key)).toEqual([keyOf("light.a"), keyOf("light.b")]);
    expect(body.faces[0]).toMatchObject({ width: 218, height: 118, columns: 1, rows: 1, png: btoa("\0\0\0\0") });
    expect(body.faces[0]).not.toHaveProperty("blob");
    // What was handed in is the app's now: not sent again.
    await shareFace(kept("light.a"));
    await atRest();
    expect(calls("faces/keep")).toHaveLength(1);
  });

  it("splits what is too much for one request, and stops for this visit when the app does not take it", async () => {
    vi.mocked(send).mockImplementation(async (path, _method, body: any) => (path === "faces/look" ? { have: [] } : { kept: body.faces.length }));
    for (let i = 0; i < 30; i++) await shareFace(kept(`light.l${i}`));
    await atRest();
    expect(calls("faces/keep").map(([, , body]) => (body as any).faces.length)).toEqual([12, 12, 6]);
    vi.mocked(send).mockClear();
    vi.mocked(send).mockRejectedValue(new Error("413"));
    for (let i = 30; i < 60; i++) await shareFace(kept(`light.l${i}`));
    await atRest();
    expect(calls("faces/keep")).toHaveLength(1);
  });
});
