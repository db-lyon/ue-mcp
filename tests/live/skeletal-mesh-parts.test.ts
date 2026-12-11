// @live-editor headless
/**
 * New SkeletalMeshes from parts of others (#2098, #2209, #2207), on the
 * garment fixture's character (garment-fixture.ts): a torso box skinned to
 * spine_01/spine_02, an arm box per side blending upperarm into lowerarm, a
 * poncho and a sash, and the engine's cube as the static part.
 *
 * - create_skeletal_mesh_from_parts keeps the torso's triangles, drops the
 *   arms with every vertex only they used, and adds the cube skinned to hand_l.
 * - bake_static_mesh_to_bone places the cube by a socket asset(add_socket)
 *   put on spine_02, follows the socket when it moves, pushes the vertices
 *   left inside the torso out of it, and reduces the engine's sphere to a
 *   triangle budget; given the Skeleton asset, it finds a mesh on it.
 * - copy_skin_weights_from_reference and weld_skeletal_mesh_seams (#2206).
 * - split_skeletal_mesh cuts the character into upper arms, lower arms, torso
 *   and garments; the upper/lower arm seam shares its vertices, so the built
 *   pieces meet with no gap and the same normals.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { importGarmentMesh, type GarmentMesh } from "./garment-fixture.js";

type Json = Record<string, any>;
const DIR = "/Game/MCPTest/SkeletalParts";
const CUBE = "/Engine/BasicShapes/Cube";
const SPHERE = "/Engine/BasicShapes/Sphere";
const SOCKET = "MCPTestPartSocket";
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let mesh: GarmentMesh;
let slots: Record<string, string> = {};

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  mesh = await importGarmentMesh(bridge, DIR, "SKM_PartsSource", false);
  for (const [key, index] of [["body", mesh.bodySection], ["poncho", mesh.ponchoSection], ["sash", mesh.sashSection]] as const) {
    const report = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: index });
    slots[key] = String(report.selection.materialSlotName);
  }
}, 600_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("create_skeletal_mesh_from_parts", () => {
  it("keeps the torso, drops the arms' vertices and adds the cube skinned to hand_l, leaving the source alone", async () => {
    const before = await call("read_skeletal_mesh_bone_vertex_bounds", { assetPath: mesh.meshPath });
    const made = await call("create_skeletal_mesh_from_parts", {
      sourceMesh: mesh.meshPath,
      destinationPath: `${DIR}/SKM_Station`,
      keepBones: ["spine_01", "spine_02"],
      parts: [{ staticMesh: CUBE, boneName: "hand_l", location: { x: 0, y: 0, z: 5 }, scale: 0.1, space: "bone", materialSlotName: "Part" }],
    });
    expect(made.created).toBe(true);
    expect(made.keptTriangles).toBeGreaterThan(0);
    expect(made.droppedTriangles).toBeGreaterThan(0);
    const byBone = made.verticesByDominantBone as Record<string, number>;
    for (const arm of ["upperarm_l", "lowerarm_l", "upperarm_r", "lowerarm_r"]) expect(byBone[arm] ?? 0).toBe(0);
    expect(byBone.hand_l).toBe(made.parts[0].vertexCount);
    expect((byBone.spine_01 ?? 0) + (byBone.spine_02 ?? 0)).toBeGreaterThan(0);
    const slotNames = (made.materialSlots as Json[]).map((s) => s.slotName);
    expect(slotNames).toContain("Part");
    expect(slotNames).toContain(slots.body);
    // Part placed relative to hand_l: 5 cm along its axis from the bone, 10 cm across.
    expect(made.parts[0].componentTransform.scale.x).toBeCloseTo(0.1, 5);

    const after = await call("read_skeletal_mesh_bone_vertex_bounds", { assetPath: mesh.meshPath });
    expect(JSON.stringify(after.bones ?? after)).toBe(JSON.stringify(before.bones ?? before));

    const again = await callBridge(bridge, "create_skeletal_mesh_from_parts", { sourceMesh: mesh.meshPath, destinationPath: `${DIR}/SKM_Station`, keepBones: [] });
    expect(again.ok && body(again).success !== false).toBe(false);
  }, 300_000);
});

describe("bake_static_mesh_to_bone (#2209)", () => {
  it("places the part by a socket, follows the socket when it moves, and pushes it out of the body", async () => {
    await call("add_socket", { assetPath: mesh.meshPath, socketName: SOCKET, boneName: "spine_02", relativeLocation: { x: 0, y: 0, z: 0 }, relativeScale: { x: 0.2, y: 0.2, z: 0.2 }, onConflict: "update" });
    const placed = await call("bake_static_mesh_to_bone", { staticMesh: CUBE, skeleton: mesh.meshPath, socketName: SOCKET, destinationPath: `${DIR}/SKM_Socketed` });
    expect(placed.created).toBe(true);
    expect(placed.boneName).toBe("spine_02");
    expect(placed.transformFrom).toBe(`socket ${SOCKET}`);
    expect(placed.relativeTransform.scale.x).toBeCloseTo(0.2, 5);
    expect(Object.keys(placed.verticesByDominantBone)).toEqual(["spine_02"]);

    // Move the socket 7 cm along the bone; the bake follows it.
    await call("set_socket_transform", { assetPath: mesh.meshPath, socketName: SOCKET, relativeLocation: { x: 7, y: 0, z: 0 } });
    const moved = await call("bake_static_mesh_to_bone", {
      staticMesh: CUBE, skeleton: mesh.meshPath, socketName: SOCKET, destinationPath: `${DIR}/SKM_Socketed`, replaceExisting: true,
      pushOutMesh: mesh.meshPath, pushOutGapCm: 0.5, pushOutReachCm: 60,
    });
    expect(moved.relativeTransform.location.x).toBeCloseTo(7, 3);
    const d = ["x", "y", "z"].map((k) => moved.componentTransform.location[k] - placed.componentTransform.location[k]);
    expect(Math.hypot(...d)).toBeCloseTo(7, 2);
    // A 20 cm cube on the spine sits inside the torso until pushed out.
    expect(moved.pushedVertexCount).toBeGreaterThan(0);

    const wrong = await callBridge(bridge, "bake_static_mesh_to_bone", { staticMesh: CUBE, skeleton: mesh.meshPath, socketName: SOCKET, boneName: "head", destinationPath: `${DIR}/SKM_Wrong` });
    expect(wrong.ok && body(wrong).success !== false).toBe(false);
  }, 300_000);

  it("takes a Skeleton asset and an explicit transform, and reduces a part to a triangle budget", async () => {
    const first = await call("bake_static_mesh_to_bone", {
      staticMesh: CUBE, skeleton: mesh.meshPath, boneName: "head", relativeTransform: { location: { x: 0, y: 0, z: 10 }, scale: 0.2 }, destinationPath: `${DIR}/SKM_Given`,
    });
    expect(first.transformFrom).toBe("relativeTransform");
    expect(Object.keys(first.verticesByDominantBone)).toEqual(["head"]);
    expect(first.skeleton).toBeTruthy();

    const budget = await call("bake_static_mesh_to_bone", {
      staticMesh: SPHERE, skeleton: first.skeleton, boneName: "head", relativeTransform: { scale: 0.1 }, maxTriangles: 100, destinationPath: `${DIR}/SKM_Budget`,
    });
    expect(budget.skeleton).toBe(first.skeleton);
    expect(budget.templateMesh).toBeTruthy();
    expect(budget.sourceTriangles).toBeGreaterThan(100);
    expect(budget.partTriangles).toBeLessThanOrEqual(100);
    expect(budget.partTriangles).toBeGreaterThan(20);
    expect(Object.keys(budget.verticesByDominantBone)).toEqual(["head"]);
  }, 300_000);
});

/** Section of meshPath whose material slot is slotName. */
async function sectionBySlot(meshPath: string, slotName: string): Promise<number> {
  for (let sectionIndex = 0; sectionIndex < 8; sectionIndex++) {
    const r = await callBridge(bridge, "read_skeletal_mesh_weight_report", { assetPath: meshPath, sectionIndex });
    if (!r.ok || body(r).success === false) break;
    if (body(r).selection.materialSlotName === slotName) return sectionIndex;
  }
  throw new Error(`${meshPath} has no section on slot ${slotName}`);
}
const share = (report: Json, bone: string): number => (report.bones as Json[]).find((b) => b.boneName === bone)?.share ?? 0;

describe("copy_skin_weights_from_reference (#2206)", () => {
  it("puts the reference's torso weights back on a copy whose torso lost spine_02, and its rollback takes them off again", async () => {
    const copyPath = `${DIR}/SKM_Reweigh`;
    await call("create_skeletal_mesh_from_parts", { sourceMesh: mesh.meshPath, destinationPath: copyPath });
    const torso = await sectionBySlot(copyPath, slots.body);
    await call("restrict_skeletal_mesh_influences", { assetPath: copyPath, sectionIndex: torso, allowedBones: ["spine_01"] });
    const pinched = await call("read_skeletal_mesh_weight_report", { assetPath: copyPath, sectionIndex: torso });
    expect(share(pinched, "spine_02")).toBe(0);
    const reference = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: mesh.bodySection });
    expect(share(reference, "spine_02")).toBeGreaterThan(0);

    const dry = await call("copy_skin_weights_from_reference", { assetPath: copyPath, referenceMesh: mesh.meshPath, bones: ["spine_01", "spine_02"], dryRun: true });
    expect(dry.changedVertices).toBeGreaterThan(0);
    expect(share(await call("read_skeletal_mesh_weight_report", { assetPath: copyPath, sectionIndex: torso }), "spine_02")).toBe(0);

    const copied = await call("copy_skin_weights_from_reference", { assetPath: copyPath, referenceMesh: mesh.meshPath, bones: ["spine_01", "spine_02"] });
    expect(copied.changedVertices).toBe(dry.changedVertices);
    expect(copied.fullyCopiedVertices).toBeGreaterThan(0);
    const healed = await call("read_skeletal_mesh_weight_report", { assetPath: copyPath, sectionIndex: torso });
    expect(share(healed, "spine_02")).toBeCloseTo(share(reference, "spine_02"), 1);
    // The arms are off the region and keep their own weights.
    const arms = await call("read_skeletal_mesh_bone_vertex_bounds", { assetPath: copyPath });
    expect(JSON.stringify(arms)).toContain("upperarm_l");

    await call(copied.rollback.method, copied.rollback.payload);
    expect(share(await call("read_skeletal_mesh_weight_report", { assetPath: copyPath, sectionIndex: torso }), "spine_02")).toBe(0);
  }, 300_000);
});

describe("weld_skeletal_mesh_seams (#2206)", () => {
  it("welds the sash's two walls into one at a 1.5 cm tolerance, collapsing its edge strips, and recomputes normals", async () => {
    const copyPath = `${DIR}/SKM_Weld`;
    await call("create_skeletal_mesh_from_parts", { sourceMesh: mesh.meshPath, destinationPath: copyPath, keepBones: ["spine_01"] });
    const exact = await call("weld_skeletal_mesh_seams", { assetPath: copyPath, dryRun: true });
    expect(exact.weldedVertices).toBe(0);
    const dry = await call("weld_skeletal_mesh_seams", { assetPath: copyPath, weldToleranceCm: 1.5, dryRun: true });
    expect(dry.weldedVertices).toBeGreaterThan(0);
    const welded = await call("weld_skeletal_mesh_seams", { assetPath: copyPath, weldToleranceCm: 1.5 });
    expect(welded.weldedVertices).toBe(dry.weldedVertices);
    expect(welded.verticesAfter).toBe(welded.verticesBefore - welded.weldedVertices);
    expect(welded.collapsedTriangles).toBeGreaterThan(0);
    expect(welded.normalsRecomputed).toBe(true);
    const again = await call("weld_skeletal_mesh_seams", { assetPath: copyPath, weldToleranceCm: 1.5, dryRun: true });
    expect(again.verticesBefore).toBe(welded.verticesAfter);
    expect(again.weldedVertices).toBe(0);
  }, 300_000);
});

describe("split_skeletal_mesh", () => {
  const pieces = () => [
    { name: "UpperArms", bones: ["upperarm_l", "upperarm_r"], includeDescendants: false },
    { name: "LowerArms", bones: ["lowerarm_l", "lowerarm_r"] },
    { name: "Garments", materialSlots: [slots.poncho, slots.sash] },
    { name: "Torso", bones: ["spine_01", "spine_02"], includeDescendants: false },
  ];

  it("reports the split on a dry run without writing", async () => {
    const dry = await call("split_skeletal_mesh", { assetPath: mesh.meshPath, pieceSpecs: pieces(), destination: `${DIR}/Split`, dryRun: true });
    expect(dry.dryRun).toBe(true);
    expect(dry.pieces).toHaveLength(4);
    for (const piece of dry.pieces as Json[]) expect(piece.triangleCount).toBeGreaterThan(0);
    expect((dry.pieces as Json[]).reduce((n, p) => n + p.triangleCount, 0)).toBe(dry.triangleCount);
    expect(dry.labelledBy.materialSlot).toBe((dry.pieces as Json[]).find((p) => p.piece === "Garments").triangleCount);
    const listed = await call("list_assets", { directory: `${DIR}/Split` }).catch(() => ({ assets: [] }));
    expect((listed.assets ?? []).length).toBe(0);
  }, 120_000);

  it("writes the pieces and the arm seam meets with no gap and the same normals", async () => {
    const split = await call("split_skeletal_mesh", { assetPath: mesh.meshPath, pieceSpecs: pieces(), destination: `${DIR}/Split`, namePrefix: "SKM_Body_" });
    expect(split.created).toBe(true);
    expect(split.pieces).toHaveLength(4);
    expect(split.seamsMeasured).toBe(true);
    const upper = (split.pieces as Json[]).find((p) => p.piece === "UpperArms");
    expect(upper.assetPath).toContain(`${DIR}/Split/SKM_Body_UpperArms`);
    expect(Object.keys(upper.verticesByDominantBone).every((b) => b.startsWith("upperarm") || b.startsWith("lowerarm"))).toBe(true);
    const seam = (split.seams as Json[]).find((s) => [s.a, s.b].includes("UpperArms") && [s.a, s.b].includes("LowerArms"));
    expect(seam, JSON.stringify(split.seams)).toBeDefined();
    expect(seam.seamVertexCount).toBeGreaterThan(0);
    expect(seam.maxGapMm).toBeLessThan(0.01);
    expect(seam.maxNormalAngleDeg).toBeLessThan(1);

    const clash = await callBridge(bridge, "split_skeletal_mesh", { assetPath: mesh.meshPath, pieceSpecs: pieces(), destination: `${DIR}/Split`, namePrefix: "SKM_Body_" });
    expect(clash.ok && body(clash).success !== false).toBe(false);
  }, 300_000);
});
