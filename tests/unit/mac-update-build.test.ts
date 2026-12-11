/**
 * The two failures `ue-mcp update` hit building the bridge on a Mac with a
 * Blueprint-only UE 5.4 project (#1353): the project's engine was not found, so
 * the newest install built it, and the build asked for a `<Project>Editor`
 * target the project does not have.
 */
import { describe, expect, it } from "vitest";
import { buildInvocation, editorBuildTarget } from "../../src/editor/editor-build.js";
import { launcherLocations } from "../../src/editor/engine-root.js";
import { projectLogCandidates } from "../../src/editor/engine-observer.js";

describe("finding a launcher engine on each platform", () => {
  it("reads the Mac launcher's manifest and default install for the project's version", () => {
    const mac = launcherLocations("5.4", "darwin", { HOME: "/Users/dev" });
    expect(mac.manifests).toEqual(["/Users/dev/Library/Application Support/Epic/UnrealEngineLauncher/LauncherInstalled.dat"]);
    expect(mac.installs).toEqual(["/Users/Shared/Epic Games/UE_5.4"]);
  });

  it("keeps the Windows manifest and install bases", () => {
    const win = launcherLocations("5.4", "win32", { PROGRAMDATA: "C:\\ProgramData" });
    expect(win.manifests).toEqual(["C:\\ProgramData\\Epic\\UnrealEngineLauncher\\LauncherInstalled.dat"]);
    expect(win.installs).toContain("C:\\Program Files\\Epic Games\\UE_5.4");
  });
});

describe("the project's log on a Mac", () => {
  it("looks under ~/Library/Logs first, where the Mac editor writes it", () => {
    expect(projectLogCandidates("/work/Matrix54/Matrix54.uproject", "darwin", { HOME: "/Users/dev" })).toEqual([
      "/Users/dev/Library/Logs/Unreal Engine/Matrix54Editor/Matrix54.log",
      "/work/Matrix54/Saved/Logs/Matrix54.log",
    ]);
  });

  it("reads Saved/Logs elsewhere", () => {
    expect(projectLogCandidates("C:\\work\\P\\P.uproject", "win32", {})).toEqual(["C:\\work\\P\\Saved\\Logs\\P.log"]);
  });
});

describe("the editor target a build asks for", () => {
  const source = (files: string[]) => () => files;

  it("builds the project's own editor target when it has one", () => {
    expect(editorBuildTarget("/work/P/P.uproject", false, source(["P.Target.cs", "PEditor.Target.cs", "P"]))).toBe("PEditor");
  });

  it("builds an editor target of another name when that is the one the project has", () => {
    expect(editorBuildTarget("/work/P/P.uproject", false, source(["Game.Target.cs", "GameEditor.Target.cs"]))).toBe("GameEditor");
  });

  it("builds UnrealEditor for a Blueprint-only project, which has no Source", () => {
    expect(editorBuildTarget("/work/Matrix54/Matrix54.uproject", false, source([]))).toBe("UnrealEditor");
    const inv = buildInvocation({
      buildTool: "/Users/Shared/Epic Games/UE_5.4/Engine/Build/BatchFiles/Mac/Build.sh",
      projectPath: "/work/Matrix54/Matrix54.uproject",
      platform: "Mac",
      configuration: "Development",
      windows: false,
      target: "UnrealEditor",
    });
    expect(inv.args.slice(0, 4)).toEqual(["UnrealEditor", "Mac", "Development", "-Project=/work/Matrix54/Matrix54.uproject"]);
    expect(inv.args).toContain("-Log=/work/Matrix54/Saved/Logs/UBT-UnrealEditor.txt");
  });
});
