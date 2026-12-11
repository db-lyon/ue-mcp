// @session per-session: Reads the addressed editor's action graph to scope a run's params.
/**
 * Runtime `params` under `options_scope: flat` reach every step, and a step is
 * meant to ignore the keys it does not use. An action that knows its
 * parameters refuses an undeclared one instead (#1336), so a capture flow run
 * with `filename` stopped at its first step, `editor.set_realtime` (#2227).
 *
 * The run's registry is wrapped so a runtime key an action does not take is
 * left out of that action's options. A key the step itself declares is the
 * flow author's and still reaches the action, where an undeclared one is
 * refused as before.
 */
import type { TaskRegistry } from "@db-lyon/flowkit";
import { actionSpecOf } from "../surface/action-effects.js";
import { actionAccepts, ROUTING_PARAMS } from "../surface/action-schema.js";
import type { ToolDef } from "../surface/tool-types.js";

type Runnable = { run(): Promise<unknown> };

/** Options with the runtime keys this action does not take left out. */
export function scopeRuntimeOptions(
  taskName: string,
  options: Record<string, unknown>,
  runtimeParams: Record<string, unknown>,
  graph?: readonly ToolDef[],
): Record<string, unknown> {
  const spec = actionSpecOf(taskName, graph);
  const accepts = spec ? actionAccepts(spec) : undefined;
  // A task whose parameters cannot be known (a plugin or project task) gets everything, as before.
  if (!accepts) return options;
  let scoped: Record<string, unknown> | undefined;
  for (const key of Object.keys(options)) {
    if (!(key in runtimeParams) || options[key] !== runtimeParams[key]) continue;
    if (accepts.keys.has(key) || ROUTING_PARAMS.has(key)) continue;
    scoped ??= { ...options };
    delete scoped[key];
  }
  return scoped ?? options;
}

/** The run's registry, with flat runtime params scoped to what each action takes. */
export function withScopedRuntimeParams(
  registry: TaskRegistry,
  runtimeParams: Record<string, unknown> | undefined,
  graph?: readonly ToolDef[],
): TaskRegistry {
  if (!runtimeParams || Object.keys(runtimeParams).length === 0) return registry;
  const create = async (name: string, ctx: unknown, options: Record<string, unknown> = {}): Promise<Runnable> =>
    (await registry.create(name, ctx as never, scopeRuntimeOptions(name, options, runtimeParams, graph))) as unknown as Runnable;
  return new Proxy(registry, {
    get(target, prop, receiver) {
      if (prop === "create") return create;
      const value = Reflect.get(target, prop, receiver);
      return typeof value === "function" ? value.bind(target) : value;
    },
  });
}
