// Text and names as YAML writes them, for every YAML the editor hands out (alert-yaml.ts, automation.ts, doorbell-yaml.ts).
/** A text as a YAML string in double quotes. */
export const yamlString = (text: unknown) => `"${String(text).replace(/\\/g, "\\\\").replace(/"/g, '\\"')}"`;
/** A name as YAML writes it: a plain one bare, any other quoted. */
export const yamlName = (text: string) => (/^[a-z][a-z0-9_-]*$/.test(text) ? text : yamlString(text));
