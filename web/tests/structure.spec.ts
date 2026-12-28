// How the editor is put together (docs/PAGES.md "Code boundaries"), held on its own source: every file leans only on what
// lies under it, nothing leans on itself in a circle, nothing is exported that nobody takes, and a function fits on a
// screen and a half, as the firmware's and the app's do (tests/test_function_length.py).
import { readdirSync, readFileSync } from "node:fs";
import { dirname, join, normalize } from "node:path";
import ts from "typescript";
import { describe, expect, it } from "vitest";

const SRC = "src", MOST = 100;
const files = (readdirSync(SRC, { recursive: true }) as string[]).filter((file) => /\.(ts|vue)$/.test(file) && !/\.d\.ts$|firmware_preview/.test(file));
const scriptOf = (file: string) => {
  const text = readFileSync(join(SRC, file), "utf8");
  return file.endsWith(".vue") ? /<script[^>]*>([\s\S]*?)<\/script>/.exec(text)?.[1] ?? "" : text;
};
const sources = new Map(files.map((file) => [file, ts.createSourceFile(file, scriptOf(file), ts.ScriptTarget.Latest, true)]));

/** What a file imports of the editor itself, a type alone aside: that is gone once it is built. */
function importsOf(file: string): string[] {
  const out: string[] = [];
  for (const node of sources.get(file)!.statements) {
    if (!(ts.isImportDeclaration(node) || ts.isExportDeclaration(node)) || !node.moduleSpecifier || !ts.isStringLiteral(node.moduleSpecifier)) continue;
    const clause = ts.isImportDeclaration(node) ? node.importClause : undefined, named = clause?.namedBindings;
    if (clause?.isTypeOnly || (ts.isExportDeclaration(node) && node.isTypeOnly)) continue;
    if (clause && !clause.name && named && ts.isNamedImports(named) && named.elements.every((one) => one.isTypeOnly)) continue;
    const at = normalize(join(dirname(file), node.moduleSpecifier.text));
    const found = [at, `${at}.ts`, `${at}/index.ts`].find((path) => sources.has(path));
    if (node.moduleSpecifier.text.startsWith(".") && found) out.push(found);
  }
  return out;
}
const graph = new Map(files.map((file) => [file, importsOf(file)]));

describe("the editor's structure", () => {
  // Each folder and what it may lean on besides itself. Plain helpers stand at the root (api, i18n, types).
  const UNDER: Record<string, string[]> = {
    model: ["wasm"], wasm: ["model"], stores: ["model", "wasm", "composables", "flasher"], editor: ["model", "stores", "composables", "wasm"],
    drag: ["model", "stores", "editor", "composables"], composables: ["model", "stores", "editor", "drag", "wasm", "flasher"], flasher: ["model", "stores", "composables"],
  };
  it("leans only on what lies under it", () => {
    const wrong = files.flatMap((file) => {
      const own = file.split("/")[0], under = UNDER[own];
      return under ? graph.get(file)!.filter((to) => to.includes("/") && ![own, ...under].includes(to.split("/")[0])).map((to) => `${file} -> ${to}`) : [];
    });
    expect(wrong).toEqual([]);
  });
  it("has no circle of imports", () => {
    const state = new Map<string, "open" | "done">(), circles: string[] = [];
    const walk = (file: string, path: string[]) => {
      if (state.get(file) === "done") return;
      if (state.get(file) === "open") { circles.push([...path.slice(path.indexOf(file)), file].join(" -> ")); return; }
      state.set(file, "open");
      for (const to of graph.get(file)!) walk(to, [...path, file]);
      state.set(file, "done");
    };
    for (const file of files) walk(file, []);
    expect(circles).toEqual([]);
  });
  it("exports only what someone takes", () => {
    // What sets the editor back between two tests.
    const FOR_TESTS = /^(reset|forget)[A-Z]|^(cancelQuestions|setFlasherLoader)$/;
    const text = new Map(files.map((file) => [file, readFileSync(join(SRC, file), "utf8")]));
    const idle = files.filter((file) => file.endsWith(".ts")).flatMap((file) => sources.get(file)!.statements.flatMap((node) => {
      if (!ts.canHaveModifiers(node) || !ts.getModifiers(node)?.some((one) => one.kind === ts.SyntaxKind.ExportKeyword)) return [];
      const names = ts.isVariableStatement(node) ? node.declarationList.declarations.map((one) => one.name.getText()) : [(node as ts.FunctionDeclaration).name?.getText() ?? ""];
      return names.filter((name) => name && !ts.isTypeAliasDeclaration(node) && !ts.isInterfaceDeclaration(node) && !FOR_TESTS.test(name)
        && !new RegExp(`\\b${name}\\b`).test(text.get(file)!.replace(new RegExp(`\\b${name}\\b`), ""))
        && !files.some((other) => other !== file && new RegExp(`\\b${name}\\b`).test(text.get(other)!))).map((name) => `${file} ${name}`);
    }));
    expect(idle).toEqual([]);
  });
  it("styles no element from two components by their order", () => {
    // Two classes on one element, each with a look of its own at the same weight in another component: which wins is the
    // order the files are bundled in, and moving an import changes it. A section's grips stopped working that way.
    const looks = new Map<string, { file: string; props: Set<string> }[]>();
    const vues = files.filter((file) => file.endsWith(".vue")).map((file) => ({ file, text: readFileSync(join(SRC, file), "utf8") }));
    for (const { file, text } of vues) for (const [, css] of text.matchAll(/<style>([\s\S]*?)<\/style>/g))
      for (const [, selectors, body] of css.replace(/\/\*[\s\S]*?\*\//g, "").matchAll(/([^{}]+)\{([^{}]*)\}/g))
        for (const one of selectors.split(",")) {
          const name = /^\s*\.([\w-]+)\s*$/.exec(one)?.[1];
          if (name) looks.set(name, [...looks.get(name) ?? [], { file, props: new Set([...body.matchAll(/([\w-]+)\s*:/g)].map((found) => found[1])) }]);
        }
    const clash = new Set<string>();
    for (const { file, text } of vues) for (const [, value] of text.matchAll(/\sclass="([^"]+)"/g)) {
      const names = value.split(/\s+/).filter((name) => looks.has(name));
      for (const a of names) for (const b of names) if (a < b) for (const x of looks.get(a)!) for (const y of looks.get(b)!) {
        const both = [...x.props].filter((prop) => y.props.has(prop));
        if (x.file !== y.file && both.length) clash.add(`${file}: .${a} (${x.file}) and .${b} (${y.file}) both set ${both.join(", ")}`);
      }
    }
    expect([...clash]).toEqual([]);
  });
  it("has functions that fit on a screen and a half", () => {
    // A store or a composable is a whole of functions: what counts is its own lines, the functions with a name in it aside.
    const long: string[] = [];
    for (const [file, source] of sources) {
      const lines = (node: ts.Node) => source.getLineAndCharacterOfPosition(node.end).line - source.getLineAndCharacterOfPosition(node.getStart()).line + 1;
      const named = (node: ts.Node) => ts.isFunctionDeclaration(node) || (ts.isFunctionLike(node) && ts.isVariableDeclaration(node.parent));
      const inner = (node: ts.Node): number => { let sum = 0; ts.forEachChild(node, (child) => { sum += named(child) ? lines(child) : inner(child); }); return sum; };
      const isStore = (node: ts.Node) => ts.isCallExpression(node.parent) && node.parent.expression.getText() === "defineStore";
      const isUse = (node: ts.Node) => ts.isFunctionDeclaration(node) && /^(use|create)[A-Z]/.test(node.name?.text ?? "");
      const visit = (node: ts.Node) => {
        if (ts.isFunctionLike(node) && !isStore(node) && !isUse(node) && lines(node) - inner(node) > MOST) long.push(`${file} ${(node as ts.FunctionDeclaration).name?.getText() ?? ""} ${lines(node) - inner(node)}`);
        ts.forEachChild(node, visit);
      };
      visit(source);
    }
    expect(long).toEqual([]);
  });
});
