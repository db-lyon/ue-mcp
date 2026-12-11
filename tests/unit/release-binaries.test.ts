import { describe, it, expect } from "vitest";
import { spawnSync } from "node:child_process";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import {
  ENGINES,
  REQUIRED_ENGINES,
  buildIdProblem,
  engineProblems,
  fabPluginDir,
  manifestBuildIds,
  manifestEngines,
  modulesBuildId,
  missingBinaries,
  missingMessage,
  requiredBinaries,
  requiredEngines,
} from "../../scripts/release-binaries.mjs";

const script = path.resolve(__dirname, "../../scripts/release-binaries.mjs");
const run = (version: string, assets: string[], extra: string[] = []) =>
  spawnSync(process.execPath, [script, "--version", version, ...extra], { input: assets.join("\n"), encoding: "utf-8" });

function manifestFile(version: string, engines: string[]): string {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "rb-"));
  const file = path.join(dir, `UE_MCP_Bridge-${version}-manifest.json`);
  const assets = engines.map((e) => ({ engine: e, platform: "Win64", file: `UE_MCP_Bridge-${version}-UE${e}-Win64.zip` }));
  fs.writeFileSync(file, JSON.stringify({ version, assets }));
  return file;
}

describe("release binaries gate", () => {
  it("requires a Win64 bridge for each promised engine and the manifest", () => {
    expect(REQUIRED_ENGINES).toEqual(["5.7", "5.8"]);
    expect(requiredBinaries("1.4.0-beta.3")).toEqual([
      "UE_MCP_Bridge-1.4.0-beta.3-UE5.7-Win64.zip",
      "UE_MCP_Bridge-1.4.0-beta.3-UE5.8-Win64.zip",
      "UE_MCP_Bridge-1.4.0-beta.3-manifest.json",
    ]);
  });

  it("lists every engine once, and requires 5.9 only once it is built", () => {
    const versions = ENGINES.map((e) => e.version);
    expect(new Set(versions).size).toBe(versions.length);
    for (const e of ENGINES) expect(["always", "when-built"]).toContain(e.required);
    expect(requiredEngines()).toEqual(["5.7", "5.8"]);
    expect(requiredEngines(["5.8"])).toEqual(["5.7", "5.8"]);
    expect(requiredEngines(["5.7", "5.8", "5.9"])).toEqual(["5.7", "5.8", "5.9"]);
    // An engine the table does not name is never required.
    expect(requiredEngines(["5.6"])).toEqual(["5.7", "5.8"]);
  });

  it("reads the build set off a manifest", () => {
    const m = JSON.parse(fs.readFileSync(manifestFile("1.5.0", ["5.7", "5.9"]), "utf8"));
    expect(manifestEngines(m)).toEqual(["5.7", "5.9"]);
    expect(manifestEngines(null)).toEqual([]);
  });

  it("names what a release is missing, and nothing when it has all of it", () => {
    expect(missingBinaries("1.4.0-beta.2", ["ue-mcp.tar.gz"])).toEqual(requiredBinaries("1.4.0-beta.2"));
    expect(missingBinaries("1.4.0-beta.3", [...requiredBinaries("1.4.0-beta.3"), "ue-mcp.tar.gz"])).toEqual([]);
    // Another version's binaries do not count.
    expect(missingBinaries("1.4.0-beta.3", requiredBinaries("1.4.0-beta.1"))).toHaveLength(3);
  });

  it("says how to fix it", () => {
    const m = missingMessage("1.4.0-beta.2", ["UE_MCP_Bridge-1.4.0-beta.2-UE5.8-Win64.zip"]);
    expect(m).toContain("UE_MCP_Bridge-1.4.0-beta.2-UE5.8-Win64.zip");
    expect(m).toContain("npm run binaries:build");
    expect(m).toContain("npm run binaries:upload");
  });

  it("fails the publish step without the binaries and passes with them", () => {
    const bad = run("1.4.0-beta.2", ["ue-mcp.tar.gz"]);
    expect(bad.status).toBe(1);
    expect(bad.stderr).toContain("UE_MCP_Bridge-1.4.0-beta.2-manifest.json");
    const good = run("1.4.0-beta.3", [...requiredBinaries("1.4.0-beta.3"), ""]);
    expect(good.status).toBe(0);
  });

  it("requires the 5.9 zip at publish when the manifest says 5.9 was built", () => {
    const today = requiredBinaries("1.5.0");
    // Today's release: no 5.9 in the build set, so none is required.
    expect(run("1.5.0", today, ["--manifest", manifestFile("1.5.0", ["5.7", "5.8"])]).status).toBe(0);
    // A missing manifest file does not invent a requirement.
    expect(run("1.5.0", today, ["--manifest", path.join(os.tmpdir(), "absent-manifest.json")]).status).toBe(0);
    const built = manifestFile("1.5.0", ["5.7", "5.8", "5.9"]);
    const bad = run("1.5.0", today, ["--manifest", built]);
    expect(bad.status).toBe(1);
    expect(bad.stderr).toContain("UE_MCP_Bridge-1.5.0-UE5.9-Win64.zip");
    const good = run("1.5.0", [...today, "UE_MCP_Bridge-1.5.0-UE5.9-Win64.zip"], ["--manifest", built]);
    expect(good.status).toBe(0);
  });

  it("refuses a preview engine's BuildId at publish", () => {
    expect(buildIdProblem("5.9", "61469031")).toBeNull();
    expect(buildIdProblem("5.9", "61500000")).toBeNull();
    expect(buildIdProblem("5.9", "60738873")).toMatch(/preview/);
    expect(buildIdProblem("5.8", "55116800")).toBeNull();
    expect(buildIdProblem("5.8", "1a2b-guid")).toMatch(/not a launcher release/);
    expect(buildIdProblem("5.6", "1")).toBeNull();
    for (const e of ENGINES) expect(Number.isInteger(e.minBuildId)).toBe(true);

    const dir = fs.mkdtempSync(path.join(os.tmpdir(), "rb-"));
    const file = path.join(dir, "UE_MCP_Bridge-1.5.0-manifest.json");
    const asset = (e: string, buildId: string) => ({ engine: e, platform: "Win64", file: `UE_MCP_Bridge-1.5.0-UE${e}-Win64.zip`, buildId });
    const assets = [...requiredBinaries("1.5.0"), "UE_MCP_Bridge-1.5.0-UE5.9-Win64.zip"];
    fs.writeFileSync(file, JSON.stringify({ version: "1.5.0", assets: [asset("5.7", "47537391"), asset("5.8", "55116800"), asset("5.9", "60738873")] }));
    const bad = run("1.5.0", assets, ["--manifest", file]);
    expect(bad.status).toBe(1);
    expect(bad.stderr).toContain("UE 5.9: engine BuildId 60738873");
    fs.writeFileSync(file, JSON.stringify({ version: "1.5.0", assets: [asset("5.7", "47537391"), asset("5.8", "55116800"), asset("5.9", "61469031")] }));
    expect(run("1.5.0", assets, ["--manifest", file]).status).toBe(0);
  });

  describe("an engine the binaries build may use (#1894)", () => {
    function fakeEngine(engineId: string, fab: { id: string; where?: "Fab" | "Marketplace" } | null): string {
      const root = fs.mkdtempSync(path.join(os.tmpdir(), "rb-engine-"));
      const modules = (dir: string, id: string) => {
        fs.mkdirSync(path.join(dir, "Binaries", "Win64"), { recursive: true });
        fs.writeFileSync(path.join(dir, "Binaries", "Win64", "UnrealEditor.modules"), JSON.stringify({ BuildId: id, Modules: {} }));
      };
      modules(path.join(root, "Engine"), engineId);
      if (fab) {
        const dir = fab.where === "Marketplace" ? path.join(root, "Engine", "Plugins", "Marketplace", "FabPlugin") : path.join(root, "Engine", "Plugins", "Fab");
        fs.mkdirSync(path.join(dir, "Source", "Fab", "Public", "Importers"), { recursive: true });
        fs.writeFileSync(path.join(dir, "Fab.uplugin"), "{}");
        fs.writeFileSync(path.join(dir, "Source", "Fab", "Public", "Importers", "GenericAssetImporter.h"), "");
        modules(dir, fab.id);
      }
      return root;
    }

    it("accepts a released engine with its own Fab plugin, in either place", () => {
      expect(engineProblems(fakeEngine("61469031", { id: "61469031" }), "5.9")).toEqual([]);
      const market = fakeEngine("55116800", { id: "55116800", where: "Marketplace" });
      expect(fabPluginDir(market)).toContain("FabPlugin");
      expect(engineProblems(market, "5.8")).toEqual([]);
    });

    it("refuses a preview, a missing Fab plugin, and a Fab plugin built for another engine build", () => {
      const preview = engineProblems(fakeEngine("60738873", { id: "61469031" }), "5.9");
      expect(preview.join("\n")).toMatch(/preview/);
      expect(preview.join("\n")).toMatch(/built for engine BuildId 61469031 and the engine is 60738873/);
      const noFab = engineProblems(fakeEngine("61469031", null), "5.9");
      expect(noFab).toHaveLength(1);
      expect(noFab[0]).toMatch(/Fab UE Plugin > Install to Engine/);
    });
  });

  it("reads each asset's engine BuildId, and passes a manifest from before it with a warning", () => {
    const modules = path.join(fs.mkdtempSync(path.join(os.tmpdir(), "rb-")), "UnrealEditor.modules");
    fs.writeFileSync(modules, "﻿" + JSON.stringify({ BuildId: "60738873", Modules: {} }));
    expect(modulesBuildId(modules)).toBe("60738873");
    expect(modulesBuildId(`${modules}.missing`)).toBeNull();
    expect(manifestBuildIds({ version: "1", assets: [{ file: "a.zip", buildId: "7" }, { file: "b.zip" }] })).toEqual({ "a.zip": "7", "b.zip": null });

    const today = requiredBinaries("1.5.0");
    const old = run("1.5.0", today, ["--manifest", manifestFile("1.5.0", ["5.7", "5.8"])]);
    expect(old.status).toBe(0);
    expect(old.stderr).toMatch(/record no engine BuildId/);
  });
});
