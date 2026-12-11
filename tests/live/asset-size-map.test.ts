// @live-editor headless
/**
 * asset(size_map) (#2154): a material instance's closure holds its parent
 * material, the sizes come from the saved package files, the chain to the
 * parent is reported, and a directory run measures every asset in it.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/SizeMap";
const PARENT = `${DIR}/M_SizeParent`;
const CHILD = `${DIR}/MI_SizeChild`;

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  await call("create_folder", { path: DIR });
  await call("create_material", { name: "M_SizeParent", packagePath: DIR });
  await call("create_material_instance", { name: "MI_SizeChild", packagePath: DIR, parentPath: PARENT });
  await call("save_asset", { assetPaths: [PARENT, CHILD] });
}, 180_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("asset size_map", () => {
  it("sums a material instance's hard closure from disk and explains how it reaches the parent", async () => {
    const map = await call("asset_size_map", { assetPaths: [CHILD], pathsTo: [PARENT, "/Game/NoSuch/Package"] });
    expect(map.dependencies).toBe("hard");
    expect((map.roots as Json[]).length, JSON.stringify(map)).toBe(1);
    const root = (map.roots as Json[])[0];
    expect(root.root).toBe(CHILD);
    expect(root.class).toBe("MaterialInstanceConstant");
    expect(root.ownBytes).toBeGreaterThan(0);
    expect(root.packageCount).toBeGreaterThanOrEqual(2);
    expect(root.totalBytes).toBeGreaterThan(root.ownBytes);
    const top = root.topPackages as Json[];
    expect(top.map((p) => p.package)).toEqual(expect.arrayContaining([CHILD, PARENT]));
    expect(top.find((p) => p.package === PARENT)?.class).toBe("Material");
    expect((root.directDependencies as Json[]).some((d) => d.package === PARENT && d.closureBytes > 0)).toBe(true);
    expect(root.pathsTo[PARENT]).toEqual([CHILD, PARENT]);
    expect(root.pathsTo["/Game/NoSuch/Package"]).toBeNull();
  }, 120_000);

  it("measures every asset in a directory as its own root", async () => {
    const map = await call("asset_size_map", { directory: DIR, directBreakdown: false, topN: 5 });
    const roots = (map.roots as Json[]).map((r) => r.root).sort();
    expect(roots).toEqual([CHILD, PARENT].sort());
    const parent = (map.roots as Json[]).find((r) => r.root === PARENT)!;
    const child = (map.roots as Json[]).find((r) => r.root === CHILD)!;
    expect(child.totalBytes).toBeGreaterThan(parent.totalBytes);
    expect(child.directDependencies).toBeUndefined();
  }, 120_000);
});
