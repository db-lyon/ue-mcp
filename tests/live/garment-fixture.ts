/**
 * A small rigged character with a poncho, written as a binary glTF and imported
 * as a SkeletalMesh, for the garment-fit live tests (#2175, #2176, #2177).
 *
 * glTF is Y-up and in metres. The skeleton is root, pelvis, spine_01, spine_02,
 * neck_01 and head, with clavicle, upperarm, lowerarm and hand on each side.
 * Three materials make three render sections:
 *
 *   Body    A closed torso box (x +-0.15, y 0.9 to 1.5, z +-0.1) and a closed box
 *           along each arm, skinned to the spine and arm bones.
 *   Poncho  An open shell around the torso whose front panel sits at z = 0.08,
 *           2 cm inside the torso's front face, so its middle penetrates the
 *           body, plus a cape over the shoulders and arms. The cape and the
 *           shell's outer columns are weighted heavily to the arm bones, the way
 *           automatic skinning weights a poncho.
 *   Sash    A closed box 1 cm thick in front of the body, skinned to spine_01:
 *           a double-walled garment, two sheets with opposed normals.
 *   Wrap    Only on request: an open tube around the lower torso whose front is
 *           lined 0.8 cm inside, so it is partly double-walled, with two quads
 *           missing from its back (#2180).
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { callBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

type Json = Record<string, any>;
type V3 = [number, number, number];

export const BONES = [
  "root", "pelvis", "spine_01", "spine_02", "neck_01", "head",
  "clavicle_l", "upperarm_l", "lowerarm_l", "hand_l",
  "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r",
] as const;
type Bone = (typeof BONES)[number];
const PARENT: Record<Bone, Bone | null> = {
  root: null, pelvis: "root", spine_01: "pelvis", spine_02: "spine_01", neck_01: "spine_02", head: "neck_01",
  clavicle_l: "spine_02", upperarm_l: "clavicle_l", lowerarm_l: "upperarm_l", hand_l: "lowerarm_l",
  clavicle_r: "spine_02", upperarm_r: "clavicle_r", lowerarm_r: "upperarm_r", hand_r: "lowerarm_r",
};
const AT: Record<Bone, V3> = {
  root: [0, 0, 0], pelvis: [0, 0.9, 0], spine_01: [0, 1.05, 0], spine_02: [0, 1.25, 0], neck_01: [0, 1.5, 0], head: [0, 1.62, 0],
  clavicle_l: [0.05, 1.45, 0], upperarm_l: [0.18, 1.45, 0], lowerarm_l: [0.42, 1.45, 0], hand_l: [0.65, 1.45, 0],
  clavicle_r: [-0.05, 1.45, 0], upperarm_r: [-0.18, 1.45, 0], lowerarm_r: [-0.42, 1.45, 0], hand_r: [-0.65, 1.45, 0],
};
export const ARM_BONES = ["upperarm_l", "lowerarm_l", "hand_l", "upperarm_r", "lowerarm_r", "hand_r"];
export const PONCHO_ALLOWED = ["spine_01", "spine_02", "neck_01", "clavicle_l", "clavicle_r"];

type Influence = [Bone, number][];

/** Vertices and triangles of one primitive, welded on a lattice so shared corners are one vertex. */
class Builder {
  positions: V3[] = [];
  weights: Influence[] = [];
  indices: number[] = [];
  private keys = new Map<string, number>();

  vertex(p: V3, weigh: (p: V3) => Influence): number {
    const key = p.map((v) => v.toFixed(5)).join(",");
    const found = this.keys.get(key);
    if (found !== undefined) return found;
    this.positions.push(p);
    this.weights.push(weigh(p));
    this.keys.set(key, this.positions.length - 1);
    return this.positions.length - 1;
  }

  /** A subdivided quad from corner o along u and v, facing u x v. */
  quad(o: V3, u: V3, v: V3, n: number, weigh: (p: V3) => Influence): void {
    const at = (i: number, j: number): number => this.vertex(
      [o[0] + (u[0] * i + v[0] * j) / n, o[1] + (u[1] * i + v[1] * j) / n, o[2] + (u[2] * i + v[2] * j) / n], weigh);
    for (let i = 0; i < n; i++) {
      for (let j = 0; j < n; j++) {
        const a = at(i, j), b = at(i + 1, j), c = at(i + 1, j + 1), d = at(i, j + 1);
        this.indices.push(a, b, c, a, c, d);
      }
    }
  }

  /** A closed box with outward-facing triangles. */
  box(min: V3, max: V3, n: number, weigh: (p: V3) => Influence): void {
    const [x0, y0, z0] = min;
    const [x1, y1, z1] = max;
    const dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
    this.quad([x0, y0, z1], [dx, 0, 0], [0, dy, 0], n, weigh); // +z
    this.quad([x1, y0, z0], [-dx, 0, 0], [0, dy, 0], n, weigh); // -z
    this.quad([x1, y0, z1], [0, 0, -dz], [0, dy, 0], n, weigh); // +x
    this.quad([x0, y0, z0], [0, 0, dz], [0, dy, 0], n, weigh); // -x
    this.quad([x0, y1, z1], [dx, 0, 0], [0, 0, -dz], n, weigh); // +y
    this.quad([x0, y0, z0], [dx, 0, 0], [0, 0, dz], n, weigh); // -y
  }
}

const blend = (a: Bone, b: Bone, t: number): Influence => {
  const w = Math.min(1, Math.max(0, t));
  if (w <= 0) return [[a, 1]];
  if (w >= 1) return [[b, 1]];
  return [[a, 1 - w], [b, w]];
};
const torsoWeight = (p: V3): Influence => blend("spine_01", "spine_02", (p[1] - 1.1) / 0.2);
const armWeight = (p: V3): Influence => {
  const side = p[0] > 0 ? "l" : "r";
  const x = Math.abs(p[0]);
  return blend(`upperarm_${side}` as Bone, `lowerarm_${side}` as Bone, (x - 0.38) / 0.08);
};
/** What automatic skinning tends to give a poncho: the outer half rides on the arms. */
const ponchoWeight = (p: V3): Influence => {
  const side = p[0] > 0 ? "l" : "r";
  const x = Math.abs(p[0]);
  if (x > 0.4) return [[`lowerarm_${side}` as Bone, 0.7], [`upperarm_${side}` as Bone, 0.3]];
  if (x > 0.17) return [[`upperarm_${side}` as Bone, 0.8], ["spine_02", 0.2]];
  if (x > 0.08) return [[`upperarm_${side}` as Bone, 0.5], ["spine_02", 0.5]];
  return p[1] > 1.3 ? [["spine_02", 0.7], ["neck_01", 0.3]] : [["spine_01", 0.5], ["spine_02", 0.5]];
};

/** A double-walled sash: a closed box 1 cm thick hanging in front of the body. */
function sashPrimitive(): Builder {
  const b = new Builder();
  b.box([-0.2, 0.6, 0.2], [0.2, 0.85, 0.21], 8, () => [["spine_01", 1]]);
  return b;
}

export const WRAP = { segments: 48, rows: 10, liningFirst: 3, liningLast: 21, holes: [[4, 36], [6, 40]] as [number, number][] };

/**
 * A partly double-walled garment with holes: an elliptical tube around the lower
 * torso, open at the top and bottom, with a lining 0.8 cm inside its front, facing
 * the body, and two missing quads in its back.
 */
function wrapPrimitive(): Builder {
  const b = new Builder();
  const { segments, rows, liningFirst, liningLast, holes } = WRAP;
  const y0 = 0.92, y1 = 1.2;
  const at = (inset: number, i: number, j: number): V3 => {
    const t = (2 * Math.PI * (j % segments)) / segments;
    return [(0.24 - inset) * Math.cos(t), y0 + ((y1 - y0) * i) / rows, (0.17 - inset) * Math.sin(t)];
  };
  const missing = new Set(holes.map(([i, j]) => `${i},${j}`));
  for (let i = 0; i < rows; i++) {
    for (let j = 0; j < segments; j++) {
      if (missing.has(`${i},${j}`)) continue;
      // u up and v around the tube face up x tangent: outward.
      const a = b.vertex(at(0, i, j), torsoWeight), c = b.vertex(at(0, i + 1, j), torsoWeight);
      const d = b.vertex(at(0, i + 1, j + 1), torsoWeight), e = b.vertex(at(0, i, j + 1), torsoWeight);
      b.indices.push(a, c, d, a, d, e);
    }
    for (let j = liningFirst; j < liningLast; j++) {
      const a = b.vertex(at(0.008, i, j), torsoWeight), c = b.vertex(at(0.008, i + 1, j), torsoWeight);
      const d = b.vertex(at(0.008, i + 1, j + 1), torsoWeight), e = b.vertex(at(0.008, i, j + 1), torsoWeight);
      b.indices.push(a, d, c, a, e, d);
    }
  }
  return b;
}

function bodyPrimitive(): Builder {
  const b = new Builder();
  b.box([-0.15, 0.9, -0.1], [0.15, 1.5, 0.1], 8, torsoWeight);
  b.box([0.17, 1.41, -0.04], [0.68, 1.49, 0.04], 6, armWeight);
  b.box([-0.68, 1.41, -0.04], [-0.17, 1.49, 0.04], 6, armWeight);
  return b;
}

function ponchoPrimitive(): Builder {
  const b = new Builder();
  const y0 = 1.0, y1 = 1.44, zf = 0.08, zb = -0.12, x = 0.17, n = 10;
  b.quad([-x, y0, zf], [2 * x, 0, 0], [0, y1 - y0, 0], n, ponchoWeight); // front, inside the torso
  b.quad([x, y0, zb], [-2 * x, 0, 0], [0, y1 - y0, 0], n, ponchoWeight); // back
  b.quad([x, y0, zf], [0, 0, zb - zf], [0, y1 - y0, 0], n, ponchoWeight); // +x side
  b.quad([-x, y0, zb], [0, 0, zf - zb], [0, y1 - y0, 0], n, ponchoWeight); // -x side
  b.quad([-0.6, 1.53, zf], [1.2, 0, 0], [0, 0, zb - zf], 16, ponchoWeight); // cape over the shoulders and arms
  return b;
}

/** Writes the character to a .glb and returns its path. */
export function writeGarmentGlb(dir: string = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-garment-")), withWrap = false): string {
  const prims = [bodyPrimitive(), ponchoPrimitive(), sashPrimitive(), ...(withWrap ? [wrapPrimitive()] : [])];
  const chunks: Buffer[] = [];
  const views: Json[] = [];
  const accessors: Json[] = [];
  let offset = 0;
  const push = (data: Buffer, target?: number): number => {
    const padded = Buffer.concat([data, Buffer.alloc((4 - (data.length % 4)) % 4)]);
    views.push({ buffer: 0, byteOffset: offset, byteLength: data.length, ...(target ? { target } : {}) });
    chunks.push(padded);
    offset += padded.length;
    return views.length - 1;
  };
  const accessor = (a: Json): number => { accessors.push(a); return accessors.length - 1; };

  const meshPrims = prims.map((p, material) => {
    const pos = Buffer.alloc(p.positions.length * 12);
    const min: V3 = [Infinity, Infinity, Infinity];
    const max: V3 = [-Infinity, -Infinity, -Infinity];
    p.positions.forEach((v, i) => v.forEach((c, k) => {
      pos.writeFloatLE(c, i * 12 + k * 4);
      min[k] = Math.min(min[k], c);
      max[k] = Math.max(max[k], c);
    }));
    const joints = Buffer.alloc(p.positions.length * 8);
    const weights = Buffer.alloc(p.positions.length * 16);
    p.weights.forEach((inf, i) => {
      for (let k = 0; k < 4; k++) {
        const entry = inf[k];
        joints.writeUInt16LE(entry ? BONES.indexOf(entry[0]) : 0, i * 8 + k * 2);
        weights.writeFloatLE(entry ? entry[1] : 0, i * 16 + k * 4);
      }
    });
    const idx = Buffer.alloc(p.indices.length * 4);
    p.indices.forEach((v, i) => idx.writeUInt32LE(v, i * 4));
    return {
      attributes: {
        POSITION: accessor({ bufferView: push(pos, 34962), componentType: 5126, count: p.positions.length, type: "VEC3", min, max }),
        JOINTS_0: accessor({ bufferView: push(joints, 34962), componentType: 5123, count: p.positions.length, type: "VEC4" }),
        WEIGHTS_0: accessor({ bufferView: push(weights, 34962), componentType: 5126, count: p.positions.length, type: "VEC4" }),
      },
      indices: accessor({ bufferView: push(idx, 34963), componentType: 5125, count: p.indices.length, type: "SCALAR" }),
      material,
    };
  });

  const ibm = Buffer.alloc(BONES.length * 64);
  BONES.forEach((bone, i) => {
    const m = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -AT[bone][0], -AT[bone][1], -AT[bone][2], 1];
    m.forEach((v, k) => ibm.writeFloatLE(v, i * 64 + k * 4));
  });
  const ibmAccessor = accessor({ bufferView: push(ibm), componentType: 5126, count: BONES.length, type: "MAT4" });

  const nodes: Json[] = BONES.map((bone) => {
    const parent = PARENT[bone];
    const at = AT[bone];
    const base = parent ? AT[parent] : [0, 0, 0];
    const children = BONES.map((b, i) => (PARENT[b] === bone ? i : -1)).filter((i) => i >= 0);
    return { name: bone, translation: [at[0] - base[0], at[1] - base[1], at[2] - base[2]], ...(children.length ? { children } : {}) };
  });
  nodes.push({ name: "GarmentCharacter", mesh: 0, skin: 0 });

  const gltf = {
    asset: { version: "2.0", generator: "ue-mcp live test fixture" },
    scene: 0,
    scenes: [{ nodes: [0, BONES.length] }],
    nodes,
    meshes: [{ name: "GarmentCharacter", primitives: meshPrims }],
    skins: [{ joints: BONES.map((_, i) => i), inverseBindMatrices: ibmAccessor, skeleton: 0 }],
    materials: [
      { name: "Body", pbrMetallicRoughness: { baseColorFactor: [0.8, 0.65, 0.55, 1], metallicFactor: 0, roughnessFactor: 1 } },
      { name: "Poncho", pbrMetallicRoughness: { baseColorFactor: [0.2, 0.4, 0.8, 1], metallicFactor: 0, roughnessFactor: 1 } },
      { name: "Sash", pbrMetallicRoughness: { baseColorFactor: [0.7, 0.2, 0.2, 1], metallicFactor: 0, roughnessFactor: 1 } },
      ...(withWrap ? [{ name: "Wrap", pbrMetallicRoughness: { baseColorFactor: [0.3, 0.6, 0.3, 1], metallicFactor: 0, roughnessFactor: 1 } }] : []),
    ],
    buffers: [{ byteLength: offset }],
    bufferViews: views,
    accessors,
  };
  const bin = Buffer.concat(chunks);
  let json = Buffer.from(JSON.stringify(gltf), "utf8");
  json = Buffer.concat([json, Buffer.alloc((4 - (json.length % 4)) % 4, 0x20)]);
  const header = Buffer.alloc(12);
  header.writeUInt32LE(0x46546c67, 0);
  header.writeUInt32LE(2, 4);
  header.writeUInt32LE(12 + 8 + json.length + 8 + bin.length, 8);
  const chunk = (type: number, data: Buffer): Buffer => {
    const h = Buffer.alloc(8);
    h.writeUInt32LE(data.length, 0);
    h.writeUInt32LE(type, 4);
    return Buffer.concat([h, data]);
  };
  const file = path.join(dir, "GarmentCharacter.glb");
  fs.writeFileSync(file, Buffer.concat([header, chunk(0x4e4f534a, json), chunk(0x004e4942, bin)]));
  return file;
}

async function must(bridge: EditorBridge, method: string, params: Json): Promise<Json> {
  const r: TestResult = await callBridge(bridge, method, params);
  const body = r.result && typeof r.result === "object" ? (r.result as Json) : {};
  if (!r.ok || body.success === false) throw new Error(`${method}: ${r.error ?? JSON.stringify(r.result)}`);
  return body;
}

export interface GarmentMesh {
  meshPath: string;
  bodySection: number;
  ponchoSection: number;
  sashSection: number;
  /** Only when imported with the wrap. */
  wrapSection?: number;
}

/** Imports the character into dir and finds its render sections by material slot. */
export async function importGarmentMesh(bridge: EditorBridge, dir: string, name: string, createPhysicsAsset: boolean, withWrap = false): Promise<GarmentMesh> {
  const file = writeGarmentGlb(undefined, withWrap);
  const imported = await must(bridge, "import_skeletal_mesh", {
    filePath: file, packagePath: dir, name, importMaterials: true, importTextures: false,
    importAnimations: false, createPhysicsAsset, replaceExisting: true, save: true,
  });
  fs.rmSync(path.dirname(file), { recursive: true, force: true });
  const meshPath = String((imported.meshes as Json[])[0].assetPath);
  const sections: Record<string, number> = {};
  for (const sectionIndex of withWrap ? [0, 1, 2, 3] : [0, 1, 2]) {
    const report = await must(bridge, "read_skeletal_mesh_weight_report", { assetPath: meshPath, sectionIndex });
    sections[String(report.selection.materialSlotName).toLowerCase()] = sectionIndex;
  }
  const find = (name: string): number => {
    const found = Object.entries(sections).find(([slot]) => slot.includes(name))?.[1];
    if (found === undefined) throw new Error(`No ${name} section by material slot: ${JSON.stringify(sections)}`);
    return found;
  };
  return {
    meshPath, bodySection: find("body"), ponchoSection: find("poncho"), sashSection: find("sash"),
    ...(withWrap ? { wrapSection: find("wrap") } : {}),
  };
}
