/**
 * Epic's off-by-default plugins whose headers the bridge includes are compiled
 * in only where the project enables them: their UHT-generated headers exist
 * only then, and a source-built engine has none for a plugin it never built.
 * The published binaries' host project enables them, so the binaries keep the
 * handlers. A plugin added to one list and not the other fails here.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { describe, expect, it } from "vitest";

const root = path.resolve(__dirname, "../..");
const buildCs = fs.readFileSync(path.join(root, "plugin/ue_mcp_bridge/Source/UE_MCP_Bridge/UE_MCP_Bridge.Build.cs"), "utf-8");
const binaries = fs.readFileSync(path.join(root, "scripts/binaries.mjs"), "utf-8");
const uplugin = JSON.parse(fs.readFileSync(path.join(root, "plugin/ue_mcp_bridge/UE_MCP_Bridge.uplugin"), "utf-8")) as { Plugins: Array<{ Name: string; Enabled?: boolean; Optional?: boolean }> };

const gated = [...buildCs.matchAll(/ProjectEnables\(Target, "([A-Za-z]+)"\)/g)].map((m) => m[1]);
const hosted = JSON.parse((/const HOST_OPTIONAL_PLUGINS = (\[[^\]]*\])/.exec(binaries) ?? [, "[]"])[1]) as string[];

describe("the bridge and Epic's experimental plugins", () => {
  it("gates each one it includes on the project enabling it", () => {
    expect(gated.sort()).toEqual(["ModelContextProtocol", "SemanticSearch", "ToolsetRegistry"]);
  });

  it("enables every gated one in the host project the published binaries are built in", () => {
    expect([...hosted].sort()).toEqual([...gated].sort());
  });

  it("does not force them on in every project through its own descriptor", () => {
    for (const name of gated) {
      for (const ref of uplugin.Plugins.filter((p) => p.Name === name)) expect(ref.Enabled).toBe(false);
    }
  });

  // UBT warns "does not list plugin" for a dependency the descriptor leaves out, and accepts an
  // Optional reference by name alone; Enabled: false keeps it from turning the plugin on (#1865).
  it("lists each one as a disabled optional reference so UBT does not warn", () => {
    for (const name of gated) {
      expect(uplugin.Plugins.find((p) => p.Name === name)).toEqual({ Name: name, Enabled: false, Optional: true });
    }
  });

  // The modules loaded on demand (LoadingPhase None) link plugins that ship disabled, the same way.
  it("lists the on-demand modules' plugins as disabled optional references too", () => {
    for (const name of ["ModelViewViewModel", "PixelStreaming2"]) {
      expect(uplugin.Plugins.find((p) => p.Name === name)).toEqual({ Name: name, Enabled: false, Optional: true });
    }
  });
});
