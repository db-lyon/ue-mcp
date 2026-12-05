/**
 * `ue-mcp sources list|update`, and a source's flows reaching `ue-mcp flow`,
 * spawned against a project that borrows a folder's ue-mcp.yml. No network:
 * a git source is exercised only where the lockfile decides without fetching.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { covers } from "../helpers/covers.js";
import { plain, runCli, Sandbox } from "./harness.js";

let sb: Sandbox;
let cwd: string;

beforeAll(() => {
  sb = new Sandbox("ue-mcp-sources-cli-");
  fs.mkdirSync(sb.path("studio"), { recursive: true });
  fs.writeFileSync(sb.path("studio", "ue-mcp.yml"), [
    "flows:",
    "  bake:",
    "    description: Bake from the studio",
    "    steps:",
    "      1:",
    "        task: project.get_info",
    "",
  ].join("\n"));
  const project = sb.makeProject("Game", { config: "sources:\n  studio:\n    path: ../studio\n" });
  cwd = path.dirname(project);
});

afterAll(() => sb.cleanup());

describe("ue-mcp sources", () => {
  it("lists each source and where it comes from", async () => {
    covers("cli.sources.list");
    const [text, json] = await Promise.all([
      runCli(sb, ["sources", "list"], { cwd }),
      runCli(sb, ["sources", "list", "--json"], { cwd }),
    ]);
    expect(text.code, text.stderr).toBe(0);
    expect(plain(text.stdout)).toMatch(/studio\s+path \.\.\/studio/);
    expect(json.code, json.stderr).toBe(0);
    expect(JSON.parse(json.stdout)).toMatchObject({ ok: true, sources: [{ name: "studio", kind: "path", from: "../studio" }] });
  });

  it("puts a source's flow in flow list under its identity", async () => {
    covers("cli.sources.flows");
    const res = await runCli(sb, ["flow", "list", "--json"], { cwd });
    expect(res.code, res.stderr).toBe(0);
    const names = (JSON.parse(res.stdout) as { flows: Array<{ name: string }> }).flows.map((f) => f.name);
    expect(names).toContain("studio:bake");
  });

  it("fails --frozen on a git source with no lockfile entry, and writes nothing", async () => {
    covers("cli.sources.frozen");
    const project = sb.makeProject("Pinned", { config: "sources:\n  shared:\n    github: acme/shared-flows\n    tag: v1.0.0\n" });
    const dir = path.dirname(project);
    const res = await runCli(sb, ["sources", "list", "--frozen"], { cwd: dir });
    expect(res.code).toBe(1);
    expect(plain(res.stderr)).toContain("shared");
    expect(fs.existsSync(path.join(dir, "ue-mcp-sources.lock"))).toBe(false);

    // list never resolves a source the lockfile lacks; it points at update instead.
    const list = await runCli(sb, ["sources", "list"], { cwd: dir });
    expect(list.code).toBe(1);
    expect(plain(list.stderr)).toContain("ue-mcp sources update");
    expect(fs.existsSync(path.join(dir, "ue-mcp-sources.lock"))).toBe(false);
  });

  it("refuses to update a source the project does not declare", async () => {
    covers("cli.sources.update");
    const res = await runCli(sb, ["sources", "update", "nope"], { cwd });
    expect(res.code).toBe(1);
    expect(plain(res.stderr)).toContain("'nope' is not in the sources:");
    const ok = await runCli(sb, ["sources", "update"], { cwd });
    expect(ok.code, ok.stderr).toBe(0);
    expect(plain(ok.stdout)).toContain("Restart ue-mcp");
  });
});
