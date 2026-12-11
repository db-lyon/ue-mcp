/**
 * project(read_config) keeps array keys whole (#1819). Unreal writes an array
 * as repeated `+Key=` lines, and the reader kept only the last one, so a file
 * of gameplay tags read as a single tag.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { ProjectContext } from "../../src/config/project.js";
import { configActions } from "../../src/tools/project/config.js";
import { parseIniDocument } from "../../src/codeintel/ue-ini.js";

const tags = [
  "[/Script/GameplayTags.GameplayTagsSettings]",
  "ImportTagsFromConfig=True",
  "+GameplayTagList=(Tag=\"Ability.Jump\",DevComment=\"\")",
  "+GameplayTagList=(Tag=\"Ability.Dash\",DevComment=\"\")",
  "+GameplayTagList=(Tag=\"Ability.Roll\",DevComment=\"\")",
].join("\n");

describe("parseIniDocument", () => {
  it("returns every value of a repeated +Key= in file order, and a plain key as a string", () => {
    const { sections, arrayEntries } = parseIniDocument(tags);
    const s = sections["/Script/GameplayTags.GameplayTagsSettings"];
    expect(s.ImportTagsFromConfig).toBe("True");
    expect(s.GameplayTagList).toEqual([
      "(Tag=\"Ability.Jump\",DevComment=\"\")",
      "(Tag=\"Ability.Dash\",DevComment=\"\")",
      "(Tag=\"Ability.Roll\",DevComment=\"\")",
    ]);
    expect(arrayEntries["/Script/GameplayTags.GameplayTagsSettings"].GameplayTagList.map((e) => e.op)).toEqual(["+", "+", "+"]);
    expect(arrayEntries["/Script/GameplayTags.GameplayTagsSettings"].ImportTagsFromConfig).toBeUndefined();
  });

  it("applies this file's clears, removals and duplicates, and keeps the lines with their operators", () => {
    const { sections, arrayEntries } = parseIniDocument("[S]\n+Paths=A\n+Paths=B\n+Paths=A\n!Paths=ClearArray\n+Paths=C\n.Paths=C\n+Paths=D\n-Paths=D\n");
    expect(sections.S.Paths).toEqual(["C", "C"]);
    expect(arrayEntries.S.Paths.map((e) => `${e.op}${e.value}`)).toEqual(["+A", "+B", "+A", "!ClearArray", "+C", ".C", "+D", "-D"]);
  });

  it("treats a single operator line as an array of one", () => {
    expect(parseIniDocument("[S]\n+Only=1\n").sections.S.Only).toEqual(["1"]);
  });
});

describe("project(read_config)", () => {
  let sandbox: string;
  let ctx: { project: ProjectContext; session: undefined };

  beforeAll(() => {
    sandbox = fs.realpathSync.native(fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-readcfg-")));
    const projectDir = path.join(sandbox, "Probe");
    fs.mkdirSync(path.join(projectDir, "Config"), { recursive: true });
    fs.writeFileSync(path.join(projectDir, "Config", "DefaultGameplayTags.ini"), tags);
    const uproject = path.join(projectDir, "Probe.uproject");
    fs.writeFileSync(uproject, JSON.stringify({ FileVersion: 3, EngineAssociation: "5.8" }));
    const project = new ProjectContext();
    project.setProject(uproject);
    ctx = { project, session: undefined };
  });

  afterAll(() => fs.rmSync(sandbox, { recursive: true, force: true }));

  it("returns all of a file's gameplay tags", async () => {
    const spec = configActions.read_config;
    if (spec.kind !== "handler") throw new Error("not a handler");
    const result = (await spec.handler(ctx as never, { configName: "GameplayTags" })) as {
      sections: Record<string, Record<string, unknown>>;
      arrayEntries: Record<string, Record<string, unknown[]>>;
    };
    expect(result.sections["/Script/GameplayTags.GameplayTagsSettings"].GameplayTagList).toHaveLength(3);
    expect(result.arrayEntries["/Script/GameplayTags.GameplayTagsSettings"].GameplayTagList).toHaveLength(3);
  });
});
