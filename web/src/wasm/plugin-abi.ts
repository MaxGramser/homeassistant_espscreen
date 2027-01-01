// The number a plugin's module must carry to be loaded into this editor's preview (web/wasm/toolchain.py plugin_abi).
import renderer from "./renderer.json";

export const PREVIEW_NUMBER: string = (renderer as { plugin_abi?: string }).plugin_abi || "";
