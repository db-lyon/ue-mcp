// @live-editor headless
/**
 * Tool-menu surface (#2107): dump_tool_menus lists the registered menus and one
 * menu's sections and entries, remove_menu_entries takes an entry out of that
 * menu, and list_content_browser_data_sources reads the Content Browser data
 * sources. The removal is in memory only, and this file runs in a shard editor.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

type Json = Record<string, unknown>;
type Entry = { name: string; type: string };
type Section = { name: string; entries: Entry[] };
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

beforeAll(async () => {
  bridge = await getBridge();
}, 60_000);

afterAll(() => disconnectBridge());

describe("tool menus (#2107)", () => {
  it("lists registered menus, reads one menu's entries, and removes an entry from it", async () => {
    const all = await call("dump_tool_menus", { includeEntries: true, limit: 5000 });
    expect(Number(all.registered)).toBeGreaterThan(0);
    const menus = all.menus as Array<{ name: string; sections?: Section[] }>;
    const target = menus.find((m) => (m.sections ?? []).some((s) => s.name !== "" && s.entries.some((e) => e.name !== "" && e.name !== "None")));
    expect(target, "a registered menu with a named entry").toBeDefined();
    const section = target!.sections!.find((s) => s.name !== "" && s.entries.some((e) => e.name !== "" && e.name !== "None"))!;
    const entry = section.entries.find((e) => e.name !== "" && e.name !== "None")!;

    const one = await call("dump_tool_menus", { menuPath: target!.name });
    const sections = (one.menu as { sections: Section[] }).sections;
    expect(sections.find((s) => s.name === section.name)?.entries.map((e) => e.name)).toContain(entry.name);

    const filtered = await call("dump_tool_menus", { namePattern: target!.name });
    expect((filtered.menus as Array<{ name: string }>).map((m) => m.name)).toContain(target!.name);

    const removed = await call("remove_menu_entries", { menuPath: target!.name, entryNames: [entry.name, "MCPNoSuchEntry"] });
    expect(removed.removed).toEqual([`${section.name}.${entry.name}`]);
    expect(removed.notFound).toEqual(["MCPNoSuchEntry"]);
    const after = await call("dump_tool_menus", { menuPath: target!.name });
    const afterNames = ((after.menu as { sections: Section[] }).sections.find((s) => s.name === section.name)?.entries ?? []).map((e) => e.name);
    expect(afterNames).not.toContain(entry.name);

    // The removal's rollback puts the entry back.
    const rollback = removed.rollback as { method: string; payload: Record<string, unknown> };
    expect(rollback.method).toBe("remove_menu_entries");
    const restored = await call(rollback.method, rollback.payload);
    expect(restored.restored).toEqual([`${section.name}.${entry.name}`]);
    const back = await call("dump_tool_menus", { menuPath: target!.name });
    const backNames = ((back.menu as { sections: Section[] }).sections.find((s) => s.name === section.name)?.entries ?? []).map((e) => e.name);
    expect(backNames).toContain(entry.name);

    const missing = await callBridge(bridge, "dump_tool_menus", { menuPath: "MCP.No.Such.Menu" });
    expect(succeeded(missing)).toBe(false);
  }, 120_000);

  it("list_content_browser_data_sources names the asset data source as active", async () => {
    const out = await call("list_content_browser_data_sources");
    expect(out.activeDataSources as string[]).toEqual(expect.arrayContaining([expect.stringMatching(/Asset/i)]));
    expect(out.availableDataSources as string[]).toEqual(expect.arrayContaining(out.activeDataSources as string[]));
    expect(out.functions as string[]).toContain("ActivateDataSource");
  }, 60_000);
});
