/**
 * start_editor builds a C++ project whose modules are older than their source
 * before it launches (db-lyon/ue-mcp-studio#550): Unreal opens an out-of-date
 * build rather than rebuilding it, and an unattended editor cannot offer to.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { buildProjectIfOwed, projectBuildOwed } from "../../src/editor/project-build-owed.js";

let dir: string;
let uproject: string;
const at = (file: string, secondsAgo: number) => {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  if (!fs.existsSync(file)) fs.writeFileSync(file, file.endsWith(".uplugin") || file.endsWith(".uproject") ? "{}" : "x");
  const t = new Date(Date.now() - secondsAgo * 1000);
  fs.utimesSync(file, t, t);
};

beforeEach(() => {
  dir = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-owed-"));
  uproject = path.join(dir, "Game.uproject");
  at(uproject, 1000);
});
afterEach(() => fs.rmSync(dir, { recursive: true, force: true }));

describe("projectBuildOwed", () => {
  it("owes nothing for a project without C++", () => {
    expect(projectBuildOwed(uproject, "Win64")).toBeNull();
  });

  it("owes a build when the source is newer than the editor modules, or there are none", () => {
    at(path.join(dir, "Source", "Game", "Game.cpp"), 100);
    expect(projectBuildOwed(uproject, "Win64")).toMatch(/no editor build/);
    at(path.join(dir, "Binaries", "Win64", "UnrealEditor-Game.dll"), 200);
    expect(projectBuildOwed(uproject, "Win64")).toMatch(/Source\/Game\/Game\.cpp is newer/);
    at(path.join(dir, "Binaries", "Win64", "UnrealEditor-Game.dll"), 50);
    expect(projectBuildOwed(uproject, "Win64")).toBeNull();
  });

  it("owes a build for an enabled project plugin with newer source, and not for a disabled one", () => {
    at(path.join(dir, "Source", "Game", "Game.cpp"), 300);
    at(path.join(dir, "Binaries", "Win64", "UnrealEditor-Game.dll"), 200);
    at(path.join(dir, "Plugins", "Tool", "Tool.uplugin"), 300);
    at(path.join(dir, "Plugins", "Tool", "Source", "Tool", "Tool.cpp"), 10);
    expect(projectBuildOwed(uproject, "Win64")).toMatch(/plugin Tool/);
    fs.writeFileSync(uproject, JSON.stringify({ Plugins: [{ Name: "Tool", Enabled: false }] }));
    at(uproject, 1000);
    expect(projectBuildOwed(uproject, "Win64")).toBeNull();
  });
});

describe("buildProjectIfOwed", () => {
  beforeEach(() => at(path.join(dir, "Source", "Game", "Game.cpp"), 10));

  it("builds once, and a later start with nothing changed builds nothing", async () => {
    let builds = 0;
    const build = async () => ((builds += 1), { success: true, message: "ok" });
    expect(await buildProjectIfOwed(uproject, build)).toMatchObject({ ok: true, note: expect.stringMatching(/^Built the project's C\+\+ first/) });
    // UnrealBuildTool wrote no binaries here, as it does when nothing needs compiling: the stamp covers it.
    expect(await buildProjectIfOwed(uproject, build)).toEqual({ ok: true });
    expect(builds).toBe(1);
  });

  it("refuses the launch when the build fails, then opens the previous build on the next start", async () => {
    const build = async () => ({ success: false, message: "Game.cpp(3): error C2065" });
    const first = await buildProjectIfOwed(uproject, build);
    expect(first.ok).toBe(false);
    expect(!first.ok && first.message).toMatch(/error C2065.*start it again unchanged/s);
    const second = await buildProjectIfOwed(uproject, build);
    expect(second).toMatchObject({ ok: true, note: expect.stringMatching(/did not build last time/) });
  });
});
