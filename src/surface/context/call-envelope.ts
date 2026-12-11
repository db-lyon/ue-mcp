// @session independent: Unwraps and validates one call against the tool it names; holds nothing per editor.
/**
 * The advertised call shape of a category tool: `action` plus `args` (#1172).
 *
 * A category used to advertise one flat JSON Schema holding every parameter of
 * every one of its actions, about 2,600 properties across the surface, and the
 * MCP layer validated calls against it. The client now sees only
 *
 *     <category>(action: <enum>, args?: { ...that action's params })
 *
 * with the parameters named by each action's signature line. The flat schema
 * did not go away: it is still `ToolDef.schema`, still what describe_action and
 * the audits read, and every call is still validated against it, here, in the
 * server, with the same zod object the SDK used to build from it. A call that
 * failed validation before fails with the same message now.
 *
 * Backward compatibility: a caller that still sends flat parameters is served.
 * The advertised object passes unknown keys through, and a call is read as an
 * envelope only when everything beside `args` is a routing parameter; any other
 * top-level key makes it a flat call. That keeps `editor(invoke_function,
 * functionName, args={...})`, whose own parameter is named `args`, meaning
 * exactly what it always meant.
 */
import { z } from "zod";
import { getParseErrorMessage, normalizeObjectSchema, safeParse as sdkSafeParse } from "@modelcontextprotocol/sdk/server/zod-compat.js";
import { McpError as SdkMcpError, ErrorCode as SdkErrorCode } from "@modelcontextprotocol/sdk/types.js";
import { EDITOR_TARGET_PARAM, MIGRATE_TARGET_PARAM, ROUTING_PARAM_NAMES } from "../routing-params.js";
import type { ToolDef } from "../tool-types.js";
import { McpError, ErrorCode } from "../../core/errors.js";
import { actionAccepts, undeclaredMessage } from "../action-schema.js";

/** The key a category call nests its action's parameters under. */
export const ARGS_KEY = "args";

const ROUTING = new Set(ROUTING_PARAM_NAMES);

/**
 * Whether a tool is advertised as `action` + `args`. A tool that already
 * nests its parameters (the micro gateway) or opts out (the lean `catalog`)
 * keeps its declared shape.
 */
export function usesArgsEnvelope(tool: ToolDef): boolean {
  return !tool.options?.nestedParamsKey && !tool.options?.flatSurface && "action" in tool.schema;
}

/**
 * An object of any keys and values, advertised as it was before zod 4 added
 * `propertyNames: {type: "string"}` to every string-keyed record.
 */
export function unknownRecord(): z.ZodRecord<z.ZodString, z.ZodUnknown> {
  return z.record(z.string(), z.unknown()).meta({ propertyNames: undefined });
}

const ARGS_SCHEMA = unknownRecord()
  .optional()
  .describe("The action's parameters, named as its signature names them.");

/** The advertised raw shape: action, args, and the editor targets while they are injected. */
export function envelopeShape(tool: ToolDef): Record<string, z.ZodType> {
  const shape: Record<string, z.ZodType> = { action: tool.schema.action, [ARGS_KEY]: ARGS_SCHEMA };
  if (tool.injectedEditorParam && tool.schema[EDITOR_TARGET_PARAM]) shape[EDITOR_TARGET_PARAM] = tool.schema[EDITOR_TARGET_PARAM];
  if (tool.injectedMigrateParam && tool.schema[MIGRATE_TARGET_PARAM]) shape[MIGRATE_TARGET_PARAM] = tool.schema[MIGRATE_TARGET_PARAM];
  return shape;
}

/**
 * The advertised input schema. Unknown keys pass through, which is what lets
 * a flat call reach the server-side validation below instead of having its
 * parameters stripped by the MCP layer before the handler sees them.
 */
export function envelopeInputSchema(tool: ToolDef): z.ZodTypeAny {
  // zod 4 advertises pass-through as `additionalProperties: {}`; keep `true`.
  return z.object(envelopeShape(tool)).passthrough().meta({ additionalProperties: true });
}

/**
 * The advertised input schema of a tool without the envelope. It strips
 * unknown keys, which zod 4 no longer advertises; `additionalProperties: false`
 * keeps tools/list as it was.
 */
export function strippingInputSchema(shape: Record<string, z.ZodTypeAny>): z.ZodTypeAny {
  return z.object(shape).meta({ additionalProperties: false });
}

/**
 * The flat input schema a tool is registered and advertised with. A tool whose
 * parameters sit under a nested key (the micro gateway) passes undeclared keys
 * through, so the routing keys it honours beside `args` reach dispatch without
 * being advertised.
 */
export function flatInputSchema(tool: ToolDef, shape: Record<string, z.ZodTypeAny>): z.ZodTypeAny {
  if (!tool.options?.nestedParamsKey) return strippingInputSchema(shape);
  return z.looseObject(shape).meta({ additionalProperties: undefined });
}

/**
 * Flatten one call into the category's own parameter bag.
 *
 * Envelope: `{action, args: {...}}`, optionally with routing keys beside
 * `args`. Those win over the same keys inside it, as they do for the micro
 * gateway. Anything else is a flat call and is returned unchanged.
 */
export function unwrapArgsEnvelope(tool: ToolDef, raw: Record<string, unknown>): Record<string, unknown> {
  if (!(ARGS_KEY in raw) || raw[ARGS_KEY] === undefined) return raw;
  const { [ARGS_KEY]: args, ...rest } = raw;
  const flatKeys = Object.keys(rest).filter((k) => !ROUTING.has(k));
  const declaresArgs = ARGS_KEY in tool.schema;
  // A flat call to a category whose own parameter is called `args`.
  if (declaresArgs && (flatKeys.length > 0 || !isPlainObject(args))) return raw;
  if (!isPlainObject(args)) {
    throw new McpError(ErrorCode.INVALID_PARAMS, `${tool.name}: args must be an object holding the action's parameters.`);
  }
  // Parameters split between args and the top level are merged, unless the
  // two places disagree about one of them.
  for (const key of flatKeys) {
    if (key in args && JSON.stringify(args[key]) !== JSON.stringify(rest[key])) {
      throw new McpError(
        ErrorCode.INVALID_PARAMS,
        `${tool.name}: '${key}' is given both inside args and beside it, with different values. Pass it once, inside args.`,
      );
    }
  }
  return { ...args, ...rest };
}

function isPlainObject(value: unknown): value is Record<string, unknown> {
  return !!value && typeof value === "object" && !Array.isArray(value);
}

const objects = new WeakMap<Record<string, z.ZodType>, unknown>();

/** The object the SDK builds from a flat shape, built by the SDK's own helper so parsing and error text match it exactly. */
function flatObject(shape: Record<string, z.ZodType>): unknown {
  let obj = objects.get(shape);
  if (!obj) {
    obj = normalizeObjectSchema(shape as never);
    objects.set(shape, obj);
  }
  return obj;
}

/** Why a flat bag fails a category's shape, worded as the MCP SDK words it, or null. */
export function flatValidationMessage(tool: ToolDef, flat: Record<string, unknown>): { data?: Record<string, unknown>; message?: string } {
  // #1282: a strict contract is narrower than the shared shape, which would strip the undeclared keys and the
  // nested fields it exists to refuse. The bag goes on untouched and prepareCall holds it to the contract.
  const named = typeof flat.action === "string" && Object.hasOwn(tool.actions, flat.action) ? tool.actions[flat.action] : undefined;
  if (named?.strictParams && named.paramSpec) return { data: flat };
  // A key outside the shape would be stripped here before the per-action check
  // could refuse it, so it is refused now (#1336).
  const accepts = named ? actionAccepts(named) : undefined;
  if (accepts) {
    const stray = Object.keys(flat).filter((k) => flat[k] !== undefined && !(k in tool.schema) && !accepts.keys.has(k) && !ROUTING.has(k));
    if (stray.length > 0) {
      return { message: undeclaredMessage(flat.action as string, stray, accepts) };
    }
  }
  const parsed = sdkSafeParse(flatObject(tool.schema) as never, flat) as { success: boolean; data?: unknown; error?: unknown };
  if (parsed.success) return { data: parsed.data as Record<string, unknown> };
  return { message: `Input validation error: Invalid arguments for tool ${tool.name}: ${getParseErrorMessage(parsed.error)}` };
}

/** "object" or "array" when a schema only takes that structured shape, else null. A schema that also takes a string, or any value, is left alone. */
function structuredShape(schema: z.ZodTypeAny | undefined, depth = 0): "object" | "array" | null {
  if (!schema || depth > 8) return null;
  if (schema instanceof z.ZodOptional || schema instanceof z.ZodNullable) return structuredShape(schema.unwrap() as z.ZodTypeAny, depth + 1);
  if (schema instanceof z.ZodDefault) return structuredShape(schema.unwrap() as z.ZodTypeAny, depth + 1);
  if (schema instanceof z.ZodPipe) return structuredShape(schema.in as z.ZodTypeAny, depth + 1);
  if (schema instanceof z.ZodObject || schema instanceof z.ZodRecord) return "object";
  if (schema instanceof z.ZodArray || schema instanceof z.ZodTuple) return "array";
  if (schema instanceof z.ZodUnion) {
    const shapes = (schema.options as z.ZodTypeAny[]).map((o) => structuredShape(o, depth + 1));
    return shapes.every((x) => x === shapes[0]) ? shapes[0] : null;
  }
  return null;
}

const NUMERIC_STRING = /^\s*-?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?\s*$/;

function unwrapSchema(schema: z.ZodTypeAny | undefined, depth = 0): z.ZodTypeAny | undefined {
  if (!schema || depth > 8) return schema;
  if (schema instanceof z.ZodOptional || schema instanceof z.ZodNullable || schema instanceof z.ZodDefault) {
    return unwrapSchema(schema.unwrap() as z.ZodTypeAny, depth + 1);
  }
  if (schema instanceof z.ZodPipe) return unwrapSchema(schema.in as z.ZodTypeAny, depth + 1);
  return schema;
}

/**
 * Some clients send every number as a string (#2235: capture_scene_png's
 * width arrived as "1920", place_actor's location.x as "0"). Where the
 * declared shape takes only a number (or only a boolean) and the string is
 * one, the typed value is used, inside objects and arrays too. A schema that
 * also takes a string is left alone. Returns the same value when nothing
 * changed.
 */
function coerceScalarStrings(schema: z.ZodTypeAny | undefined, value: unknown, depth = 0): unknown {
  const s = unwrapSchema(schema);
  if (!s || depth > 8 || value === null || value === undefined) return value;
  if (typeof value === "string") {
    if (s instanceof z.ZodNumber && NUMERIC_STRING.test(value)) return Number(value);
    if (s instanceof z.ZodBoolean && (value === "true" || value === "false")) return value === "true";
    return value;
  }
  if (s instanceof z.ZodUnion) {
    const options = s.options as z.ZodTypeAny[];
    // Pick the option of the value's own kind (object or array); a union that also takes strings is not touched.
    if (options.some((o) => unwrapSchema(o) instanceof z.ZodString)) return value;
    const kind = Array.isArray(value) ? z.ZodArray : typeof value === "object" ? z.ZodObject : undefined;
    const option = kind && options.find((o) => unwrapSchema(o) instanceof kind);
    return option ? coerceScalarStrings(option, value, depth + 1) : value;
  }
  if (s instanceof z.ZodArray && Array.isArray(value)) {
    let changed = false;
    const next = value.map((item) => {
      const c = coerceScalarStrings(s.element as z.ZodTypeAny, item, depth + 1);
      if (c !== item) changed = true;
      return c;
    });
    return changed ? next : value;
  }
  if (s instanceof z.ZodObject && isPlainObject(value)) {
    const shape = s.shape as Record<string, z.ZodTypeAny>;
    let next: Record<string, unknown> | undefined;
    for (const [k, v] of Object.entries(value as Record<string, unknown>)) {
      const c = coerceScalarStrings(shape[k], v, depth + 1);
      if (c !== v) {
        next ??= { ...(value as Record<string, unknown>) };
        next[k] = c;
      }
    }
    return next ?? value;
  }
  return value;
}

/**
 * Some clients send an object or array argument JSON-encoded as a string
 * (#1370: place_actor's location arrived as "{\"x\":0,...}"). Where the
 * declared shape only takes an object or array and the string parses to one,
 * the parsed value is used. Anything else is left for validation to refuse.
 */
export function coerceJsonStringArgs(tool: ToolDef, flat: Record<string, unknown>): Record<string, unknown> {
  let out: Record<string, unknown> | undefined;
  for (const [key, value] of Object.entries(flat)) {
    const scalar = coerceScalarStrings(tool.schema[key] as z.ZodTypeAny | undefined, value);
    if (scalar !== value) {
      out ??= { ...flat };
      out[key] = scalar;
      continue;
    }
    if (typeof value !== "string") continue;
    const shape = structuredShape(tool.schema[key] as z.ZodTypeAny | undefined);
    if (!shape) continue;
    const trimmed = value.trim();
    if (!(shape === "object" ? trimmed.startsWith("{") : trimmed.startsWith("["))) continue;
    let parsed: unknown;
    try {
      parsed = JSON.parse(trimmed);
    } catch {
      continue;
    }
    const matches = shape === "array" ? Array.isArray(parsed) : isPlainObject(parsed);
    if (!matches) continue;
    out ??= { ...flat };
    out[key] = coerceScalarStrings(tool.schema[key] as z.ZodTypeAny | undefined, parsed);
  }
  return out ?? flat;
}

/**
 * Validate a flat bag against the category's declared shape, exactly as the
 * MCP layer did when that shape was the advertised one: same zod object, same
 * unknown-key stripping, and the same error text, which the SDK prefixes with
 * its InvalidParams code. Returns the parsed bag.
 */
export function validateCategoryParams(tool: ToolDef, flat: Record<string, unknown>): Record<string, unknown> {
  const result = flatValidationMessage(tool, coerceJsonStringArgs(tool, flat));
  if (result.message !== undefined) throw new SdkMcpError(SdkErrorCode.InvalidParams, result.message);
  return result.data!;
}
