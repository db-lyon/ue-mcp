/**
 * The CLI reads and strips the Session Workaround Log of a saved report, so
 * `feedback show` can say how many calls it carries and `feedback approve
 * --without-log` can post it without them (#1997).
 */
import { describe, expect, it } from "vitest";
import { stripWorkaroundLog, workaroundLogCount } from "../../src/feedback/workaround-log.js";

const body = [
  "## Summary",
  "set_class_default never saves.",
  "",
  "## Session Workaround Log",
  "2 execute_python call(s) this session:",
  "",
  "### 2026-12-10T00:00:00Z",
  "```python",
  "## a python comment that looks like a heading",
  "unreal.first()",
  "```",
  "> Result: `ok`",
  "",
  "### 2026-12-10T00:00:01Z",
  "```python",
  "unreal.second()",
  "```",
  "",
  "",
  "## Routing",
  "Matched plugin: **x**",
  "",
  "---",
  "*Submitted via ue-mcp agent feedback*",
].join("\n");

describe("saved report workaround log", () => {
  it("counts the logged calls, ignoring headings inside code", () => {
    expect(workaroundLogCount(body)).toBe(2);
    expect(workaroundLogCount("## Summary\nnothing logged")).toBe(0);
  });

  it("strips the section and keeps what follows", () => {
    const stripped = stripWorkaroundLog(body);
    expect(stripped).not.toContain("Session Workaround Log");
    expect(stripped).not.toContain("unreal.first()");
    expect(stripped).not.toContain("unreal.second()");
    expect(stripped).toContain("set_class_default never saves.\n\n## Routing");
    expect(stripped).toContain("*Submitted via ue-mcp agent feedback*");
    expect(workaroundLogCount(stripped)).toBe(0);
  });

  it("leaves a body without a log unchanged", () => {
    const plain = "## Summary\nx\n\n---\n*Submitted via ue-mcp agent feedback*";
    expect(stripWorkaroundLog(plain)).toBe(plain);
  });
});
