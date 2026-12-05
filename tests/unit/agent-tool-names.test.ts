/**
 * An agent step's tools are ue-mcp actions, whose names hold a dot
 * (`probe.echo`). Model APIs accept only `^[a-zA-Z0-9_-]{1,64}$`, so flowkit
 * 0.19 shows such a name as a safe form with an 8-hex hash suffix and maps the
 * model's call back to the action.
 */
import { describe, expect, it } from "vitest";
import { z } from "zod";
import type { LLMCompletionRequest, LLMCompletionResponse } from "@db-lyon/flowkit";
import { categoryTool } from "../../src/surface/category-tool.js";
import { buildFlowRegistry } from "../../src/flow/registry.js";
import { createFlowTool } from "../../src/flow/flow-tool.js";
import { FlowConfigSchema } from "../../src/flow/schema.js";
import { ProjectContext } from "../../src/config/project.js";
import type { ToolContext } from "../../src/surface/tool-types.js";
import type { IBridge } from "../../src/bridge/bridge.js";

const bridge: IBridge = {
  isConnected: false,
  connect: async () => {},
  retargetProject: () => ({ projectPath: null, port: 0, portSource: "default" as const, verified: true }),
  getTarget: () => ({ projectPath: null, port: 0, portSource: "default" as const, verified: true }),
  call: async () => ({}),
};

const probe = categoryTool(
  "probe",
  "Test-only category.",
  {
    echo: {
      kind: "handler",
      effect: "read",
      description: "Return the note.",
      handler: async (_ctx, params) => ({ echoed: params.note ?? null }),
    },
  },
  { note: z.string().optional() } as Record<string, z.ZodType>,
);

describe("agent step tool names", () => {
  it("shows a dotted action to the model in a safe form and runs the action it maps to", async () => {
    const requests: LLMCompletionRequest[] = [];
    const llm = {
      async complete(req: LLMCompletionRequest): Promise<LLMCompletionResponse> {
        requests.push(req);
        if (requests.length === 1) {
          return { text: "", finishReason: "tool_use", toolCalls: [{ id: "1", name: req.tools![0].name, arguments: { note: "from-agent" } }] };
        }
        return { text: "done", finishReason: "stop" };
      },
    };
    const config = FlowConfigSchema.parse({
      tasks: { ask: { class_path: "agent", options: { prompt: "Echo something.", tools: [{ task: "probe.echo" }] } } },
      flows: { ask_flow: { steps: { "1": { task: "ask" } } } },
    });
    const tool = createFlowTool(buildFlowRegistry([probe]), () => config);
    const ctx = { bridge, project: new ProjectContext(), llm } as unknown as ToolContext;
    const result = (await tool.handler(ctx, { action: "run", flowName: "ask_flow" })) as { success: boolean };

    expect(result.success).toBe(true);
    const shown = requests[0].tools!.map((t) => t.name);
    expect(shown).toHaveLength(1);
    expect(shown[0]).toMatch(/^probe_echo_[0-9a-f]{8}$/);
    // The action ran, and its answer went back to the model.
    expect(JSON.stringify(requests[1].messages)).toContain("from-agent");
  });
});
