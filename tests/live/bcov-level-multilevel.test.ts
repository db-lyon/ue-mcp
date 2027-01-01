// @live-editor headless
/**
 * Level actions that need a map of their own, run in scratch maps under /Game/MCPTest/BCov/Level: streaming
 * sub-levels and the current edit level, world settings, navmesh projection, exact-label deletes across maps,
 * actor object renames and World Partition actor descriptors. The map open before the file is reopened afterwards. Refs #1223.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, discardDirtyTestPackages, getBridge, listDirtyPackages, TEST_PREFIX, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const HOME = "/Game/MCP_Home";
const DIR = `${TEST_PREFIX}/BCov/Level`;
const SUB_NAME = "L_BCovLevel_Sub";
const SUB = `${DIR}/${SUB_NAME}`;
const PERSISTENT = `${DIR}/L_BCovLevel_Persistent`;
const TARGET = `${DIR}/L_BCovLevel_Target`;
const WP = `${DIR}/L_BCovLevel_WP`;
const RENAME = `${DIR}/L_BCovLevel_Rename`;
const MAPS = [SUB, PERSISTENT, TARGET, WP, RENAME];
const CUBE = "/Engine/BasicShapes/Cube.Cube";

type Json = Record<string, unknown>;
type Vec = { x: number; y: number; z: number };
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;
const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

let bridge: EditorBridge;
let originalMap: string | undefined;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function currentMap(): Promise<string | undefined> {
  return body(await callBridge(bridge, "get_current_level", {})).mapPackagePath as string | undefined;
}

/** Leave for the home map, then create a fresh map at path and open it. */
async function openNewMap(path: string, extra: Json = {}): Promise<Json> {
  await callBridge(bridge, "load_level", { levelPath: HOME, discardUnsaved: true });
  await callBridge(bridge, "delete_asset", { assetPath: path, force: true });
  const created = await call("create_new_level", { levelPath: path, discardUnsaved: true, ...extra });
  expect(await currentMap()).toBe(path);
  return created;
}

async function cube(label: string, location: Vec, extra: Json = {}): Promise<void> {
  await call("place_actor", { actorClass: "/Script/Engine.StaticMeshActor", label, staticMesh: CUBE, location, ...extra });
}

const countLabelled = async (prefix: string) => Number((await call("get_actors_by_class", { className: "StaticMeshActor", labelPrefix: prefix })).count);

beforeAll(async () => {
  bridge = await getBridge();
  originalMap = await currentMap();
  // MCP_Home is not checked in; demo_go_home creates it on a fresh project and loads it.
  await call("demo_go_home", { discardUnsaved: true });
}, 300_000);

afterAll(async () => {
  if (!bridge) return;
  const back = originalMap && originalMap.startsWith("/Game/") && !originalMap.startsWith(DIR) ? originalMap : HOME;
  const restored = await callBridge(bridge, "load_level", { levelPath: back, discardUnsaved: true });
  if (!succeeded(restored)) await callBridge(bridge, "load_level", { levelPath: HOME, discardUnsaved: true });
  for (const path of MAPS) await callBridge(bridge, "delete_asset", { assetPath: path, force: true });
  disconnectBridge();
}, 300_000);

describe("streaming sub-levels and the current edit level", () => {
  beforeAll(async () => {
    await openNewMap(SUB);
    await openNewMap(PERSISTENT);
  }, 300_000);

  it("add_streaming_sublevel adds a sub-level list_streaming_sublevels and list_levels report", async () => {
    const added = await call("add_streaming_sublevel", { levelPath: SUB, initiallyLoaded: true, initiallyVisible: true });
    expect(added.levelName).toBe(SUB_NAME);
    const listed = await call("list_streaming_sublevels");
    expect(listed.count).toBe(1);
    const row = (listed.sublevels as Json[])[0];
    expect(row.packageName).toBe(SUB);
    expect(row.levelName).toBe(SUB_NAME);
    expect(row.loaded).toBe(true);

    const levels = (await call("list_levels")).levels as Json[];
    expect(levels.some((l) => l.type === "persistent")).toBe(true);
    expect(levels.some((l) => l.type === "streaming" && String(l.name).endsWith(SUB_NAME))).toBe(true);
  }, 120_000);

  it("set_current_edit_level switches the level get_current_edit_level reports", async () => {
    const before = await call("get_current_edit_level");
    expect(before.isPersistent).toBe(true);
    await call("set_current_edit_level", { levelName: SUB_NAME });
    const during = await call("get_current_edit_level");
    expect(during.levelName).toBe(SUB_NAME);
    expect(during.isPersistent).toBe(false);
    await call("set_current_edit_level", { levelName: String(before.levelName) });
    expect((await call("get_current_edit_level")).isPersistent).toBe(true);
  }, 120_000);

  it("set_streaming_sublevel_properties writes visibility and offset", async () => {
    await call("set_streaming_sublevel_properties", { levelName: SUB_NAME, initiallyVisible: false, location: { x: 1000, y: 0, z: 0 } });
    const row = ((await call("list_streaming_sublevels")).sublevels as Json[])[0];
    expect(row.initiallyVisible).toBe(false);
    expect((row.location as Vec).x).toBeCloseTo(1000, 1);
  }, 120_000);

  it("remove_streaming_sublevel removes it from the persistent level", async () => {
    const out = await call("remove_streaming_sublevel", { levelName: SUB_NAME });
    expect(out.removed).toBe(true);
    expect((await call("list_streaming_sublevels")).count).toBe(0);
  }, 120_000);
});

describe("world settings and navigation in a scratch map", () => {
  it("set_world_settings writes values get_world_settings reads", async () => {
    expect(await currentMap()).toBe(PERSISTENT);
    const before = await call("get_world_settings");
    const out = await call("set_world_settings", { killZ: -4321, globalGravityZ: -500 });
    expect(out.changes).toEqual(expect.arrayContaining(["killZ", "globalGravityZ"]));
    const after = await call("get_world_settings");
    expect(Number(after.killZ)).toBeCloseTo(-4321, 1);
    expect(Number(after.globalGravityZ)).toBeCloseTo(-500, 1);
    await call("set_world_settings", { killZ: before.killZ, globalGravityZ: before.globalGravityZ });
    expect(Number((await call("get_world_settings")).killZ)).toBeCloseTo(Number(before.killZ), 1);
  }, 120_000);

  it("nav_project_point projects onto a navmesh built over a floor", async () => {
    // Cube is 100 cm: scale 30 x 30 x 1 at z 0 puts a 3000 cm floor's top face at z 50.
    await cube("BCov_Level_NavFloor", { x: 0, y: 0, z: 0 }, { scale: { x: 30, y: 30, z: 1 } });
    await call("spawn_volume", { volumeType: "NavMeshBoundsVolume", label: "BCov_Level_NavBounds", location: { x: 0, y: 0, z: 0 }, extent: { x: 2000, y: 2000, z: 500 } });
    await call("rebuild_navigation");
    let out: Json = {};
    for (let i = 0; i < 60; i++) {
      out = await call("nav_project_point", { point: { x: 200, y: 300, z: 200 }, extent: { x: 100, y: 100, z: 500 } });
      if (out.onNavMesh === true) break;
      await sleep(1000);
    }
    expect(out.onNavMesh).toBe(true);
    const projected = out.projectedLocation as Vec;
    expect(projected.x).toBeCloseTo(200, -1);
    expect(projected.z).toBeGreaterThan(30);
    expect(projected.z).toBeLessThan(150);
    const off = await call("nav_project_point", { point: { x: 9000, y: 9000, z: 200 }, extent: { x: 100, y: 100, z: 100 } });
    expect(off.onNavMesh).toBe(false);
  }, 120_000);
});

describe("exact-label deletes across maps", () => {
  beforeAll(async () => {
    await openNewMap(TARGET);
    await cube("BCov_Level_DelMe", { x: 0, y: 0, z: 100 });
    await cube("BCov_Level_Keep", { x: 300, y: 0, z: 100 });
    await call("save_level");
    // The action refuses while any package is dirty, and this file shares its editor with every file before it.
    // Their unsaved test assets and abandoned /Temp worlds are discarded rather than written into the project;
    // anything else is saved. Nothing may be left dirty when the action runs (#1444).
    await discardDirtyTestPackages(bridge, [TEST_PREFIX, "/Temp"]);
    await call("save_all_dirty", {});
    expect(await listDirtyPackages(bridge)).toEqual([]);
  }, 300_000);

  it("delete_exact_labeled_actors_in_levels previews, then deletes and saves only the named actor", async () => {
    const levels = [{ levelPath: TARGET, actorLabels: ["BCov_Level_DelMe"], expectedClassPath: "/Script/Engine.StaticMeshActor" }];
    const preview = await call("delete_exact_labeled_actors_in_levels", { levels, dryRun: true });
    expect(preview.matchedActors).toBe(1);
    expect(preview.deletedActors).toBe(0);
    expect(await countLabelled("BCov_Level_DelMe")).toBe(1);

    const out = await call("delete_exact_labeled_actors_in_levels", { levels, dryRun: false });
    expect(out.deletedActors).toBe(1);
    expect(out.restoredOriginalLevel).toBe(true);
    expect(await currentMap()).toBe(TARGET);
    expect(await countLabelled("BCov_Level_DelMe")).toBe(0);
    expect(await countLabelled("BCov_Level_Keep")).toBe(1);
  }, 300_000);
});

describe("actor object renames", () => {
  const A = "BCov_Level_RenameA";
  const B = "BCov_Level_RenameB";
  const C = "BCov_Level_RenameC";
  const nameOf = async (label: string) => String((await call("get_actor_details", { actorLabel: label })).name);

  beforeAll(async () => {
    await openNewMap(RENAME);
    await cube(A, { x: 0, y: 0, z: 100 });
    await cube(B, { x: 300, y: 0, z: 100 });
    await cube(C, { x: 600, y: 0, z: 100 });
  }, 300_000);

  it("rename_actor_object changes the object name, keeps the label and dirties the map", async () => {
    const before = await call("get_actor_details", { actorLabel: A });
    const preview = await call("rename_actor_object", { actorLabel: A, newName: "BCovRenamed_A", dryRun: true });
    expect(preview.renamedCount).toBe(0);
    expect(await nameOf(A)).toBe(before.name);

    const out = await call("rename_actor_object", { actorPath: String(before.path), newName: "BCovRenamed_A" });
    expect(out.renamedCount).toBe(1);
    const row = (out.renames as Json[])[0];
    expect(row.oldName).toBe(before.name);
    expect(row.newName).toBe("BCovRenamed_A");
    expect(row.oldPath).toBe(before.path);
    expect(String(row.newPath).endsWith(".BCovRenamed_A")).toBe(true);
    expect(out.dirtiedPackages).toContain(RENAME);

    const after = await call("get_actor_details", { actorPath: String(row.newPath) });
    expect(after.name).toBe("BCovRenamed_A");
    expect(after.label).toBe(A);
    const stale = await callBridge(bridge, "get_actor_details", { actorPath: String(before.path) });
    expect(succeeded(stale)).toBe(false);
  }, 120_000);

  it("refuses a name another object in the level holds, and renames nothing in that batch", async () => {
    const bName = await nameOf(B);
    const cName = await nameOf(C);
    const refused = await callBridge(bridge, "rename_actor_object", {
      renames: [{ actorLabel: C, newName: "BCovRenamed_C" }, { actorLabel: B, newName: "BCovRenamed_A" }],
    });
    expect(succeeded(refused)).toBe(false);
    expect(JSON.stringify(refused.result ?? refused.error)).toContain("already taken");
    expect(await nameOf(B)).toBe(bName);
    expect(await nameOf(C)).toBe(cName);
  }, 120_000);

  it("a batch with no newName names each actor after its editor label", async () => {
    const out = await call("rename_actor_object", { renames: [{ actorLabel: B }, { actorLabel: C, newName: "BCovRenamed_C" }] });
    expect(out.renamedCount).toBe(2);
    const [b, c] = out.renames as Json[];
    expect(b.generatedName).toBe(false);
    expect(b.nameSource).toBe("label");
    expect(b.newName).toBe(B);
    expect(String(b.newPath)).toBe(`${RENAME}.${RENAME.split("/").pop()}:PersistentLevel.${B}`);
    expect(await nameOf(B)).toBe(B);
    expect(c.nameSource).toBe("newName");
    expect(await nameOf(C)).toBe("BCovRenamed_C");
    expect(c.actorLabel).toBe(C);

    // The path a Sequencer possessable stores, PersistentLevel.<Label>, now resolves.
    const byPath = await call("get_actor_details", { actorPath: String(b.newPath) });
    expect(byPath.label).toBe(B);

    const rollback = out.rollback as Json;
    expect(rollback.method).toBe("rename_actor_object");
    await call("rename_actor_object", rollback.payload as Json);
    expect(await nameOf(C)).toBe(c.oldName);
    expect(await nameOf(B)).toBe(b.oldName);
  }, 120_000);

  it("a label with characters an object name may not hold becomes a valid name, and a taken one is refused", async () => {
    const SPACED = "BCov Rename (Spaced)";
    await cube(SPACED, { x: 900, y: 0, z: 100 });
    const out = await call("rename_actor_object", { actorLabel: SPACED });
    const row = (out.renames as Json[])[0];
    expect(row.nameSource).toBe("label");
    expect(row.newName).toBe("BCov_Rename__Spaced_");
    expect(await nameOf(SPACED)).toBe("BCov_Rename__Spaced_");
    expect(row.actorLabel).toBe(SPACED);

    // C's label made into a name is held by another actor: refused with a way forward.
    const cName = await nameOf(C);
    await call("rename_actor_object", { actorLabel: SPACED, newName: C });
    const refused = await callBridge(bridge, "rename_actor_object", { actorLabel: C });
    expect(succeeded(refused)).toBe(false);
    const text = JSON.stringify(refused.result ?? refused.error);
    expect(text).toContain("already taken");
    expect(text).toContain("pass newName");
    expect(await nameOf(C)).toBe(cName);
    await call("delete_actor", { actorLabel: SPACED });
  }, 120_000);

  it("an actor whose name already equals its label is reported unchanged", async () => {
    const first = await call("rename_actor_object", { actorLabel: B });
    expect((first.renames as Json[])[0].newName).toBe(B);
    const again = await call("rename_actor_object", { actorLabel: B });
    expect(again.renamedCount).toBe(0);
    expect((again.renames as Json[])[0].unchanged).toBe(true);
  }, 120_000);
});

describe("World Partition actor descriptors", () => {
  const LABEL = "BCov_Level_WPActor";
  const FOLDER = "BCov/WPFolder";
  let guid = "";
  let actorPackage = "";

  beforeAll(async () => {
    const created = await openNewMap(WP, { worldPartition: true });
    expect(created.worldPartition).toBe(true);
    await cube(LABEL, { x: 0, y: 0, z: 100 });
    await call("set_actor_folder_path", { folderPath: FOLDER, actorLabels: [LABEL] });
    await call("save_level");
    // Reopened from disk, as a saved World Partition map is used: the descriptors and the
    // pinned-actor loader belong to the loaded map, not to the one just created in memory.
    await call("load_level", { levelPath: HOME });
    await call("load_level", { levelPath: WP });
  }, 300_000);

  it("list_actor_descs finds the saved actor's descriptor", async () => {
    const out = await call("list_actor_descs", { filter: LABEL });
    expect(out.matched).toBe(1);
    const desc = (out.actorDescs as Json[])[0];
    expect(desc.label).toBe(LABEL);
    guid = String(desc.guid);
    // Reopened from disk, the actor is a descriptor until something loads it; pinning below does.
    expect(desc.loaded).toBe(false);
    expect(guid).not.toBe("");
    // The Outliner folder comes from the descriptor while the actor is not loaded.
    expect(desc.folderPath).toBe(FOLDER);
    actorPackage = String(desc.package);
    expect(actorPackage).toContain("/__ExternalActors__/");
  }, 120_000);

  it("list_actor_descs finds the descriptor by its package, full or by its tail, and names the missing ones", async () => {
    const tail = actorPackage.split("/").slice(-3).join("/");
    const missing = "/Game/__ExternalActors__/NoSuchMap/0/ZZ/NOSUCHACTOR";
    const out = await call("list_actor_descs", { packages: [actorPackage, `${tail}.uasset`, missing] });
    // Two requests name the same actor: one row, both requests satisfied.
    expect(out.matched).toBe(1);
    expect(out.unloadedMatches).toBe(1);
    expect(out.missingPackages).toEqual([missing]);
    const desc = (out.actorDescs as Json[])[0];
    expect(desc.guid).toBe(guid);
    expect(desc.label).toBe(LABEL);
    expect(desc.folderPath).toBe(FOLDER);

    // Another filter excluding the actor does not make its package missing: the map still holds it.
    const excluded = await call("list_actor_descs", { packages: [tail], loadedOnly: true });
    expect(excluded.matched).toBe(0);
    expect(excluded.missingPackages).toEqual([]);

    // A tail matches whole path segments only: "B/CDEF" is a string suffix of ".../AB/CDEF" but not a tail of it.
    const [, mid, leaf] = tail.split("/");
    const partialTail = `${mid.slice(1)}/${leaf}`;
    const partial = await call("list_actor_descs", { packages: [partialTail] });
    expect(partial.matched).toBe(0);
    expect(partial.missingPackages).toEqual([partialTail]);
  }, 120_000);

  it("load_actor_descs takes the same packages filter", async () => {
    const out = await call("load_actor_descs", { mode: "pin", packages: [actorPackage], dryRun: true });
    expect(out.matched).toBe(1);
    expect(out.missingPackages).toEqual([]);
    expect(out.pinStateChanged).toBe(0);
    const none = await call("load_actor_descs", { mode: "pin", packages: ["0/ZZ/NOSUCHACTOR"] });
    expect(none.matched).toBe(0);
    expect(none.missingPackages).toEqual(["0/ZZ/NOSUCHACTOR"]);
  }, 120_000);

  it("load_actor_descs pins and unpins the descriptor", async () => {
    const pinned = await call("load_actor_descs", { mode: "pin", guids: [guid] });
    expect(pinned.matched).toBe(1);
    expect(pinned.pinStateChanged).toBe(1);
    expect(pinned.residentAfter).toBe(1);
    // Pinning again finds it already pinned.
    expect((await call("load_actor_descs", { mode: "pin", guids: [guid] })).pinStateChanged).toBe(0);

    // A World Partition actor lives in a package named from its path, so its object name is not renamed.
    const renamed = await callBridge(bridge, "rename_actor_object", { actorLabel: LABEL, newName: "BCovWPRenamed" });
    expect(succeeded(renamed)).toBe(false);
    expect(JSON.stringify(renamed.result ?? renamed.error)).toContain("external actor package");

    const unpinned = await call("load_actor_descs", { mode: "unpin", guids: [guid] });
    expect(unpinned.pinStateChanged).toBe(1);
    expect((await call("load_actor_descs", { mode: "unpin", guids: [guid] })).pinStateChanged).toBe(0);
  }, 120_000);
});
