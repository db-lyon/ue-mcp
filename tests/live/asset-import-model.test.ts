// @live-editor headless
/**
 * asset(import_model) through the shipped server: a rigged, textured glTF
 * comes in as a skeletal mesh with its Skeleton, PhysicsAsset, animation and
 * textured material, and a textured static glTF comes in as a Nanite static
 * mesh. Each claim is read back through a second bridge action rather than
 * taken from the import's own result. Fixtures: tests/fixtures/models
 * (Khronos glTF Sample Assets, CC-BY 4.0, see ATTRIBUTION.md there).
 */
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { LiveServer, REPO_ROOT, resultJson } from "./server.js";
import { closeLiveBridges, liveTarget } from "./harness.js";

type Json = Record<string, any>;
const DIR = "/Game/MCPTest/ImportModel";
const FIXTURES = path.join(REPO_ROOT, "tests", "fixtures", "models");
const CESIUM_MAN = path.join(FIXTURES, "CesiumMan.glb");
const BOX = path.join(FIXTURES, "BoxTextured.glb");
const LABEL_PREFIX = "MCPTest_ImportModel";

const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let server: LiveServer | null = null;

async function bridgeCall(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function importModel(args: Json): Promise<{ isError: boolean; text: string; json: Json }> {
  const r = await server!.call("asset", { action: "import_model", args: { timeoutMs: 300_000, ...args } });
  let json: Json = {};
  try { json = resultJson<Json>(r); } catch { /* an error result is text */ }
  return { isError: r.isError, text: r.text, json };
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_actors", { labelPrefix: LABEL_PREFIX });
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  server = await LiveServer.start({ projects: [(await liveTarget()).uproject] });
}, 600_000);

afterAll(async () => {
  await server?.close();
  if (bridge) {
    await callBridge(bridge, "delete_actors", { labelPrefix: LABEL_PREFIX });
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  }
  disconnectBridge();
  closeLiveBridges();
}, 300_000);

describe("asset(import_model)", () => {
  it("imports a rigged, textured glTF as a skeletal mesh with skeleton, physics, animation and textured material, and places it", async () => {
    const r = await importModel({
      filePath: CESIUM_MAN,
      destination: `${DIR}/Skeletal`,
      name: `${LABEL_PREFIX}_Man`,
      place: true,
      location: { x: 0, y: 300, z: 0 },
    });
    expect(r.isError, r.text).toBe(false);
    const res = r.json;
    expect(res.kind).toBe("skeletal");
    expect(res.mesh.path).toBe(`${DIR}/Skeletal/${LABEL_PREFIX}_Man.${LABEL_PREFIX}_Man`);
    expect(res.skeleton.boneCount).toBeGreaterThan(1);
    expect(res.physicsAsset).toMatch(/^\/Game\/MCPTest\/ImportModel\/Skeletal\//);
    expect(res.animations.length).toBeGreaterThanOrEqual(1);
    expect(res.animations[0].playLength).toBeGreaterThan(0);
    expect(res.textures.length).toBeGreaterThanOrEqual(1);
    expect(res.materials.length).toBeGreaterThanOrEqual(1);
    expect(res.materials.some((m: Json) => m.textures.length > 0), JSON.stringify(res)).toBe(true);
    expect(res.actor.label).toBe(`${LABEL_PREFIX}_Man`);

    // Read back independently.
    const skeleton = await bridgeCall("get_skeleton_info", { assetPath: res.mesh.path });
    expect(skeleton.boneCount).toBe(res.skeleton.boneCount);
    const anims = await bridgeCall("list_assets", { directory: `${DIR}/Skeletal`, classFilter: "AnimSequence", includeMetadata: true });
    expect(anims.assets.length).toBeGreaterThanOrEqual(1);
    expect(anims.assets[0].metadata.skeletonPath).toContain(res.skeleton.path.split(".")[0]);
    const info = await bridgeCall("get_mesh_info", { assetPath: res.mesh.path });
    expect(info.materialSlots.every((s: Json) => s.isDefaultFallback === false)).toBe(true);
    const actor = await bridgeCall("get_actor_details", { actorLabel: res.actor.label });
    expect(JSON.stringify(actor)).toContain(`${LABEL_PREFIX}_Man`);
  }, 300_000);

  it("imports a textured static glTF as a Nanite static mesh, then skips and refuses a second import by onConflict", async () => {
    const args = { filePath: BOX, destination: `${DIR}/Static` };
    const r = await importModel(args);
    expect(r.isError, r.text).toBe(false);
    const res = r.json;
    expect(res.kind).toBe("static");
    // Interchange may file the mesh in a subfolder of the destination.
    expect(res.mesh.path).toMatch(new RegExp(`^${DIR}/Static/(.+/)?BoxTextured\\.BoxTextured$`));
    expect(res.mesh.nanite).toBe(true);
    expect(res.textures.length).toBeGreaterThanOrEqual(1);
    expect(res.materials.some((m: Json) => m.textures.length > 0), JSON.stringify(res)).toBe(true);
    expect(res.skeleton).toBeUndefined();

    const nanite = await bridgeCall("get_nanite_info", { assetPath: res.mesh.path });
    expect(nanite.naniteEnabled).toBe(true);

    const skipped = await importModel(args);
    expect(skipped.isError, skipped.text).toBe(false);
    expect(skipped.json.skipped).toBe(true);
    expect(skipped.json.importedAssets).toEqual([]);

    const refused = await importModel({ ...args, onConflict: "error" });
    expect(refused.isError).toBe(true);
    expect(refused.text).toMatch(/already exists/);
  }, 300_000);
});
