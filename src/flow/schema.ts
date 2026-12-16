// @session independent: Shared flow schema declarations.
import { z } from "zod";
import { EngineConfigSchema, FlowDefinitionSchema, FlowStepSchema, FlowStepsSchema } from "@db-lyon/flowkit";
import { GuardsSchema } from "./guard-schema.js";
import { EDITOR_LOSS_POLICIES } from "./editor-loss.js";

/**
 * The `ue-mcp:` block at the top of ue-mcp.yml. Hosts project-level config
 * that every collaborator should share. Per-user-per-device preferences
 * (e.g. feedback approval mode) and machine-only state (e.g. installedHooks)
 * live in `~/.ue-mcp/state.json`, not here.
 *
 *   ue-mcp:
 *     version: 1
 *     contentRoots: ["/Game/"]
 *     disable: ["gas"]
 *     http: { enabled: false, port: 7723 }
 */
export const FlowVersionSchema = z.object({
  // Absent reads as 1, so a layer that only sets preferences still loads.
  version: z.literal(1).default(1),
  contentRoots: z.array(z.string()).optional(),
  disable: z.array(z.string()).optional(),
  http: z
    .object({
      enabled: z.boolean().optional(),
      port: z.number().int().min(1).max(65535).optional(),
      host: z.string().optional(),
    })
    .optional(),
}).passthrough();

export const FlowProjectSchema = z.object({
  name: z.string().optional(),
  engine: z.string().optional(),
}).optional();

export const GitSnapshotSchema = z.object({
  enabled: z.boolean().default(false),
  paths: z.array(z.string()).default(["Content", "Config"]),
  snapshot_dir: z.string().default(".ue-mcp/snapshot.git"),
  max_age_hours: z.number().default(24),
}).optional();

/**
 * A plugin entry in the user's ue-mcp.yml.
 * `name` is the npm package; `version` is optional and honored at resolve time.
 */
export const PluginEntrySchema = z.object({
  name: z.string().min(1),
  version: z.string().optional(),
});

export type PluginEntry = z.infer<typeof PluginEntrySchema>;

/** A step's key is its place in the run order; the runner sorts steps by it as a number. */
export const STEP_KEY_RULE = 'a flow step key is its run order. Use a nonnegative safe integer without leading zeros, such as "1" or "2"';
export const FlowStepKeySchema = z.string().refine((key) => FlowStepsSchema.keyType.safeParse(key).success, {
  message: STEP_KEY_RULE,
});

/** flowkit's flow definition plus what ue-mcp adds to it. See flow/editor-loss.ts. */
export const UeMcpFlowDefinitionSchema = FlowDefinitionSchema.extend({
  // Defer project key errors to plan/run so one bad flow cannot block startup.
  // Plugin manifests validate keys immediately through FlowStepKeySchema.
  steps: z.record(z.string(), FlowStepSchema).default({}),
  on_editor_loss: z.enum(EDITOR_LOSS_POLICIES).optional(),
  editor_loss_timeout_seconds: z.number().positive().optional(),
});

export const FlowConfigSchema = EngineConfigSchema.extend({
  flows: z.record(z.string(), UeMcpFlowDefinitionSchema).default({}),
  "ue-mcp": FlowVersionSchema.optional(),
  project: FlowProjectSchema,
  git_snapshot: GitSnapshotSchema,
  plugins: z.array(PluginEntrySchema).default([]),
  guards: GuardsSchema,
});

export type FlowConfig = z.infer<typeof FlowConfigSchema>;

/**
 * A source's ue-mcp.yml, as another project borrows it through `sources:`.
 * The flow config without `plugins:` and the `ue-mcp:` block, which configure
 * the source's own server; flows keep `on_editor_loss`.
 */
export const SourceConfigSchema = FlowConfigSchema.omit({ plugins: true, "ue-mcp": true });
