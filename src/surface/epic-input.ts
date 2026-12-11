// @session independent: Pure argument shaping for one wrapped engine tool call; no editor to scope it to.
/**
 * The argument envelope for a wrapped engine tool.
 *
 * Unreal's toolset registry takes one nested `input` object; a ue-mcp category
 * takes flat, canonical parameters. This is the seam between them, and it is
 * what lets a generated Epic action be called exactly like a native one:
 *
 *     gas(action="epic_list_attributes", className="UMyHealthSet")
 *
 * rather than making a caller hand-assemble `input`. An explicit `input` still
 * wins, and `inputJson` is the raw escape hatch.
 *
 * This used to live inside the runtime enrichment that built Epic actions from
 * the live catalog. It moved out when those actions became declared modules:
 * generated code calls `epicToolCall`, so nothing has to read a catalog at
 * startup to know how to dispatch one.
 */
import { z } from "zod";
import { McpError, ErrorCode } from "../core/errors.js";
import { coerceAssetPathValue } from "./asset-path.js";

/** The shape of one wrapped tool's JSON Schema, as far as this needs it. */
export interface EpicInputSchema {
  readonly properties?: Readonly<Record<string, unknown>>;
  readonly required?: readonly string[];
}

interface SchemaProp {
  type?: string;
  properties?: Record<string, unknown>;
  required?: string[];
  enum?: readonly string[];
  items?: unknown;
}

/**
 * Why a value does not fit its recorded property, naming the field, or
 * undefined when it fits (#1281). Checks enums and array/struct shape only;
 * field names and enum spellings match case-insensitively, as the engine reads them.
 */
export function epicValueProblem(propValue: unknown, value: unknown, at: string): string | undefined {
  const prop = asProp(propValue);
  if (!prop || isAssetRefProp(prop) || value === undefined || value === null) return undefined;
  if (prop.type === "string" && prop.enum?.length && typeof value === "string") {
    const want = value.toLowerCase();
    if (!prop.enum.some((e) => e.toLowerCase() === want)) {
      return `${at} is ${JSON.stringify(value)}, which is not one of ${prop.enum.join(", ")}`;
    }
  }
  if (prop.type === "array") {
    if (!Array.isArray(value)) return `${at} must be an array, got ${typeof value}`;
    for (let i = 0; i < value.length; i++) {
      const problem = epicValueProblem(prop.items, value[i], `${at}[${i}]`);
      if (problem) return problem;
    }
  }
  if (prop.type === "object" && prop.properties) {
    if (typeof value !== "object" || Array.isArray(value)) return `${at} must be an object, got ${Array.isArray(value) ? "array" : typeof value}`;
    const fields = Object.entries(prop.properties);
    for (const [key, field] of Object.entries(value as Record<string, unknown>)) {
      const match = fields.find(([name]) => name.toLowerCase() === key.toLowerCase());
      const problem = match ? epicValueProblem(match[1], field, `${at}.${key}`) : undefined;
      if (problem) return problem;
    }
  }
  return undefined;
}

/** The zod shape of one recorded property, for describe_action's nested fields and enums. */
export function epicPropZod(propValue: unknown, depth = 0): z.ZodTypeAny {
  const prop = asProp(propValue);
  if (!prop) return z.unknown();
  if (isAssetRefProp(prop)) return z.union([z.string(), z.record(z.string(), z.unknown())]);
  switch (prop.type) {
    case "string":
      return prop.enum?.length ? z.enum(prop.enum as [string, ...string[]]) : z.string();
    case "number": return z.number();
    case "integer": return z.number().int();
    case "boolean": return z.boolean();
    case "array": return z.array(prop.items && depth < 4 ? epicPropZod(prop.items, depth + 1) : z.unknown());
    case "object": {
      if (!prop.properties || depth >= 4) return z.record(z.string(), z.unknown());
      const shape = Object.fromEntries(Object.entries(prop.properties)
        .map(([k, v]) => [k, epicPropZod(v, depth + 1).optional()]));
      return z.object(shape).passthrough().meta({ additionalProperties: true });
    }
    default: return z.unknown();
  }
}

function asProp(value: unknown): SchemaProp | undefined {
  return value && typeof value === "object" ? (value as SchemaProp) : undefined;
}

/** True when a schema property is the engine's `{ refPath }` object reference. */
function isAssetRefProp(prop: SchemaProp | undefined): boolean {
  return !!prop && prop.type === "object" && !!prop.properties && "refPath" in prop.properties;
}

/**
 * Expand a bare package path to the object path an engine reference needs:
 * `/Game/X/SG_A` becomes `/Game/X/SG_A.SG_A` (#1289). A path that already names
 * an object, a subobject, or nothing mount-rooted is returned as given.
 */
export function expandRefPath(value: string): string {
  const path = value.trim().replace(/\\/g, "/");
  if (!path.startsWith("/") || path.includes(":")) return value;
  const leaf = path.slice(path.lastIndexOf("/") + 1);
  if (leaf === "" || leaf.includes(".") || path.split("/").filter(Boolean).length < 2) return value;
  return `${path}.${leaf}`;
}

/** A `{ refPath }` value with its path expanded; anything else unchanged. */
function expandRefValue(value: unknown): unknown {
  if (typeof value === "string") return { refPath: expandRefPath(value) };
  if (value && typeof value === "object" && !Array.isArray(value)) {
    const ref = (value as Record<string, unknown>).refPath;
    if (typeof ref === "string") return { ...(value as Record<string, unknown>), refPath: expandRefPath(ref) };
  }
  return value;
}

function parseObjectish(value: unknown): unknown {
  if (typeof value !== "string") return value;
  const trimmed = value.trim();
  if (!trimmed.startsWith("{") && !trimmed.startsWith("[")) return value;
  try {
    return JSON.parse(trimmed);
  } catch {
    return value;
  }
}

/** Render one required property as the JSON a caller should send for it. */
function exampleFor(name: string, prop: SchemaProp | undefined): string {
  if (isAssetRefProp(prop)) return `"${name}": { "refPath": "/Game/UI/WBP_Example" }`;
  if (prop?.type === "number" || prop?.type === "integer") return `"${name}": 0`;
  if (prop?.type === "boolean") return `"${name}": false`;
  if (prop?.type === "array") return `"${name}": []`;
  if (prop?.type === "object") return `"${name}": {}`;
  return `"${name}": "..."`;
}

/**
 * Build the `input` object for one wrapped engine tool call.
 *
 * Throws INVALID_PARAMS naming the exact shape to send when a required
 * argument cannot be assembled, rather than dispatching a call the engine will
 * reject with "input params Json is empty".
 */
/**
 * The keys a wrapped engine tool's action accepts beside its own properties:
 * the `input` object and the raw `inputJson`, and the category's canonical
 * asset path, which fills the tool's one unresolved asset reference.
 */
export const EPIC_ENVELOPE_KEYS = ["input", "inputJson"] as const;

/**
 * The Graph DSL tools that rewrite a Blueprint's graphs. epic_call_tool checks
 * what such a rewrite would delete before it runs and refuses unless the caller
 * passes allowDestructive (#1908).
 */
const DSL_REWRITE_TOOLS: ReadonlySet<string> = new Set([
  "BlueprintToolsets.BlueprintDslToolset.Write",
  "BlueprintToolsets.BlueprintDslToolset.Edit",
]);

/** The bridge's own switches a wrapped tool takes beside its arguments. */
export function epicBridgeKeys(tool: { readonly name: string } | undefined): string[] {
  return tool && DSL_REWRITE_TOOLS.has(tool.name) ? ["allowDestructive"] : [];
}
export const EPIC_ASSET_KEYS = ["assetPath", "path"] as const;

export function resolveEpicToolInput(
  toolName: string,
  schema: EpicInputSchema | undefined,
  params: Record<string, unknown>,
): { input?: unknown; inputJson?: unknown } {
  // An explicit raw JSON string is the caller taking full control.
  if (typeof params.inputJson === "string" && params.inputJson.trim() !== "") {
    return { inputJson: params.inputJson };
  }

  const props = schema?.properties;
  if (!props) return { input: params.input, inputJson: params.inputJson };

  const given = parseObjectish(params.input);
  const input: Record<string, unknown> =
    given && typeof given === "object" && !Array.isArray(given)
      ? { ...(given as Record<string, unknown>) }
      : {};

  const propNames = Object.keys(props);
  const required = schema?.required ?? [];

  // 1. Top-level parameters the tool's own schema names. These are declared in
  //    the category's zod shape by the generator, so they now survive the MCP
  //    layer instead of being stripped before dispatch.
  for (const name of propNames) {
    if (input[name] !== undefined) continue;
    const flat = params[name];
    if (flat === undefined || flat === null || flat === "") continue;
    input[name] = parseObjectish(flat);
  }

  // 2. The category's canonical asset path fills the tool's asset reference,
  //    but only when exactly one is still unresolved, so nothing is guessed.
  //    Required references are counted first: an optional one is never filled
  //    while the tool has a required reference, because the asset path names
  //    the required one, and an optional reference often means "none" (a
  //    widget tool's startWidget left out describes the whole tree, #1993).
  const refNames = propNames.filter((n) => isAssetRefProp(asProp(props[n])));
  const requiredRefs = refNames.filter((n) => required.includes(n));
  const unresolvedRefs = (requiredRefs.length > 0 ? requiredRefs : refNames).filter((n) => input[n] === undefined);
  const canonicalAsset = EPIC_ASSET_KEYS.map((k) => coerceAssetPathValue(params[k])).find((v) => v !== undefined);
  if (unresolvedRefs.length === 1 && canonicalAsset) {
    input[unresolvedRefs[0]] = canonicalAsset;
  }

  // A widget reference given as a widget's name, as widget(read_tree) reports it,
  // names that widget inside the tool's Widget Blueprint: <object>:WidgetTree.<name>
  // (#1993). The Blueprint is the tool's Blueprint reference, else the asset path.
  const blueprintRef = refNames.find((n) => /blueprint/i.test(n) && input[n] !== undefined);
  const blueprintValue = blueprintRef ? input[blueprintRef] : canonicalAsset;
  const blueprintPath = typeof blueprintValue === "string"
    ? blueprintValue
    : (blueprintValue && typeof blueprintValue === "object" ? (blueprintValue as Record<string, unknown>).refPath : undefined);
  if (typeof blueprintPath === "string" && blueprintPath.startsWith("/")) {
    for (const name of refNames) {
      if (!/widget$/i.test(name) || /blueprint/i.test(name)) continue;
      const value = input[name];
      const bare = typeof value === "string" ? value
        : (value && typeof value === "object" ? (value as Record<string, unknown>).refPath : undefined);
      if (typeof bare !== "string" || !/^[A-Za-z_][\w-]*$/.test(bare.trim())) continue;
      input[name] = { refPath: `${expandRefPath(blueprintPath.split(":")[0])}:WidgetTree.${bare.trim()}` };
    }
  }

  // Every reference, flat or inside an explicit `input`, takes the object path.
  for (const name of propNames) {
    const prop = asProp(props[name]);
    if (input[name] === undefined) continue;
    if (isAssetRefProp(prop)) input[name] = expandRefValue(input[name]);
    // A list of references, once its item schema is recorded (#1281).
    else if (prop?.type === "array" && isAssetRefProp(asProp(prop.items)) && Array.isArray(input[name])) {
      input[name] = (input[name] as unknown[]).map(expandRefValue);
    }
  }

  // 3. Refuse rather than dispatch a call the engine will reject anyway: a
  //    value off its recorded shape, named by field, then a missing argument.
  for (const name of propNames) {
    const problem = epicValueProblem(props[name], input[name], name);
    if (problem) {
      throw new McpError(ErrorCode.INVALID_PARAMS, `${toolName}: ${problem}. project(action="describe_action") lists every field and value.`);
    }
  }
  const missing = required.filter((n) => input[n] === undefined);
  if (missing.length > 0) {
    const known = new Set<string>([...propNames, "action", "allowDestructive", ...EPIC_ENVELOPE_KEYS]);
    const ignored = Object.keys(params).filter(
      (k) => !known.has(k) && params[k] !== undefined && params[k] !== null,
    );
    const shape = missing.map((n) => exampleFor(n, asProp(props[n]))).join(", ");
    throw new McpError(
      ErrorCode.INVALID_PARAMS,
      `${toolName} is missing required argument(s): ${missing.join(", ")}. `
      + `Pass them in 'input', for example {"input": {${shape}}}.`
      + (ignored.length > 0
        ? ` These top-level parameters are not arguments of this tool and were not sent: ${ignored.join(", ")}.`
        : ""),
    );
  }

  return { input };
}

/**
 * The bridge arguments for one wrapped engine tool, so the whole of an Epic
 * action's dispatch is a declaration plus this one function.
 */
export function epicToolCall(
  toolset: string,
  tool: string,
  schema: EpicInputSchema | undefined,
  params: Record<string, unknown>,
): Record<string, unknown> {
  // allowDestructive is the bridge's own switch, read by epic_call_tool's guard
  // on Graph DSL rewrites (#1908), so it rides beside `input` rather than in it.
  const optIn = params.allowDestructive === true && epicBridgeKeys({ name: tool }).length > 0
    ? { allowDestructive: true }
    : {};
  return { toolset, tool, ...resolveEpicToolInput(tool, schema, params), ...optIn };
}

/**
 * The top-level parameters a wrapped tool forwards: the properties its own
 * input schema names. The `input` escape hatch and the asset-path fallback are
 * the category's spellings, not the tool's, so they are not listed.
 */
export function epicForwardedParams(schema: EpicInputSchema | undefined): string[] {
  return Object.keys(schema?.properties ?? {}).filter((n) => n !== "action");
}

/** The engine tool a generated `epic_*` action wraps, declared on the action. */
export interface EpicToolRef {
  readonly toolset: string;
  /** The qualified tool name, e.g. `UMGToolSet.UMGToolSet.GetWidgets`. */
  readonly name: string;
  /** The recorded engine versions (major.minor) whose registry has this tool. */
  readonly engines?: readonly string[];
  /**
   * The same tool as a newer engine ships it under another toolset, for the
   * engines that no longer carry this one. One action keeps its name across
   * the rename; the attached engine decides which tool a call reaches.
   */
  readonly successors?: readonly EpicToolSuccessor[];
}

/** A newer engine's replacement for a wrapped tool, with its own arguments. */
export interface EpicToolSuccessor {
  readonly toolset: string;
  readonly name: string;
  readonly engines: readonly string[];
  /** The successor's input schema; what it forwards. */
  readonly schema?: EpicInputSchema;
  /** Older argument names the successor spells differently, old to new. */
  readonly rename?: Readonly<Record<string, string>>;
}

/** "5.8" out of "5.8", "5.8.1" or "5.8.0-12345+++UE5+Release-5.8"; null when there is none. */
export function engineMinor(version: string | null | undefined): string | null {
  const m = /^(\d+)\.(\d+)/.exec(String(version ?? "").trim());
  return m ? `${Number(m[1])}.${Number(m[2])}` : null;
}

/** The successor an editor on `engineVersion` should be sent, or undefined for the tool itself. */
export function epicSuccessorFor(
  tool: EpicToolRef | undefined,
  engineVersion: string | null | undefined,
): EpicToolSuccessor | undefined {
  const editor = engineMinor(engineVersion);
  if (!tool?.successors || !editor) return undefined;
  return tool.successors.find((s) => s.engines.includes(editor));
}

/** `params` with every renamed argument under its new name, at the top level and inside `input`. */
export function renameEpicParams(
  params: Record<string, unknown>,
  rename: Readonly<Record<string, string>> | undefined,
): Record<string, unknown> {
  if (!rename) return params;
  const move = (bag: Record<string, unknown>): Record<string, unknown> => {
    const out = { ...bag };
    for (const [from, to] of Object.entries(rename)) {
      if (out[from] !== undefined && out[to] === undefined) out[to] = out[from];
      if (from !== to) delete out[from];
    }
    return out;
  };
  const out = move(params);
  const given = parseObjectish(out.input);
  if (given && typeof given === "object" && !Array.isArray(given)) out.input = move(given as Record<string, unknown>);
  return out;
}

type ParamMapper = (p: Record<string, unknown>) => Record<string, unknown>;

/**
 * How a bridge action turns its parameters into the bridge call's arguments:
 * its own `mapParams`, the envelope for a declared `epicTool`, or none (the bag
 * is sent as given). Every dispatch route asks here. With the attached engine's
 * version, a wrapped tool that engine replaced is sent as its successor.
 */
export function paramMapperOf(spec: {
  mapParams?: ParamMapper;
  epicTool?: EpicToolRef;
  epicSchema?: EpicInputSchema;
}, engineVersion?: string | null): ParamMapper | undefined {
  if (spec.mapParams) return spec.mapParams;
  const tool = spec.epicTool;
  if (!tool) return undefined;
  const successor = epicSuccessorFor(tool, engineVersion);
  if (successor) {
    return (p) => epicToolCall(successor.toolset, successor.name, successor.schema, renameEpicParams(p, successor.rename));
  }
  return (p) => epicToolCall(tool.toolset, tool.name, spec.epicSchema, p);
}
