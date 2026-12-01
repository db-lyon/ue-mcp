// @session independent: Pure merge of a plugin's declared defaults with a project's overrides.
/**
 * A plugin's own settings: the `config:` defaults its manifest declares, with
 * the project's overrides under `pluginConfig.<slug>` laid over them. The
 * project's layers (user, project, local) are already merged by the time they
 * reach the loader, so this is the last step. `groups` stays the flow-group
 * toggle map and is never part of a plugin's settings.
 */
import type { TaskConstructor } from "@db-lyon/flowkit";

const RESERVED_KEYS = new Set(["groups"]);

type Plain = Record<string, unknown>;

function isPlain(v: unknown): v is Plain {
  return typeof v === "object" && v !== null && !Array.isArray(v);
}

function clone(v: unknown): unknown {
  if (Array.isArray(v)) return v.map(clone);
  if (isPlain(v)) return mergeInto({}, v);
  return v;
}

/** Lay `over` on `base` in place: objects merge, arrays and scalars replace, null deletes the key. */
function mergeInto(base: Plain, over: Plain): Plain {
  for (const [key, value] of Object.entries(over)) {
    if (value === null) {
      delete base[key];
    } else if (isPlain(value) && isPlain(base[key])) {
      mergeInto(base[key] as Plain, value);
    } else {
      base[key] = clone(value);
    }
  }
  return base;
}

/** The overrides a project's `pluginConfig.<slug>` entry carries: every key except the reserved ones. */
export function pluginOverrides(entry: Plain | undefined): Plain {
  const out: Plain = {};
  for (const [k, v] of Object.entries(entry ?? {})) if (!RESERVED_KEYS.has(k)) out[k] = v;
  return out;
}

/** Plugin defaults with project overrides over them: a new object, deep-merged, nulls removed. */
export function mergePluginConfig(defaults: Plain | undefined, overrides: Plain | undefined): Plain {
  return mergeInto(mergeInto({}, defaults ?? {}), overrides ?? {});
}

export function deepFreeze<T>(value: T): T {
  if (typeof value === "object" && value !== null && !Object.isFrozen(value)) {
    Object.freeze(value);
    for (const child of Object.values(value)) deepFreeze(child);
  }
  return value;
}

/**
 * A task class whose instances read the plugin's merged, frozen settings as
 * `this.config`. Every route reaches a plugin task through the registry
 * entries built from this class, so the settings are the same on a tool call,
 * a view call, a daemon call and a flow step.
 */
export function withPluginConfig(ctor: TaskConstructor, config: Plain): TaskConstructor {
  const frozen = deepFreeze(config);
  const Base = ctor as unknown as new (...args: unknown[]) => object;
  // A guard already has its own `this.config`, the options it was declared with.
  if ("config" in Base.prototype) return ctor;
  class WithPluginConfig extends Base {}
  Object.defineProperty(WithPluginConfig.prototype, "config", { get: () => frozen, enumerable: false, configurable: true });
  Object.defineProperty(WithPluginConfig, "name", { value: ctor.name });
  return WithPluginConfig as unknown as TaskConstructor;
}
