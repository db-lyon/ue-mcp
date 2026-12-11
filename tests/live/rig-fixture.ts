/**
 * Mannequin-like rigged characters written as binary glTF, for the rig compare
 * and fit live tests (#2190, #2191).
 *
 * The reference is 1.8 m tall in an A-pose, facing glTF +Z, with every bone frame
 * aligned to the world axes, twist bones on the arms and IK bones under the root.
 * A foreign variant keeps the bone names (without the twist and IK bones) and
 * changes everything else a rig from another source changes: its height, the
 * axis it faces, a T-pose, longer arms, and bone frames whose +Y runs along the
 * limb. Each body part is a box skinned rigidly to its bone, in the mesh node
 * the part belongs to ("Body" or "Arms").
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";

type Json = Record<string, any>;
type V3 = [number, number, number];
type Q = [number, number, number, number]; // x, y, z, w

interface BoneDef { name: string; parent: string | null; at: V3 }

const add = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const mul = (a: V3, s: number): V3 => [a[0] * s, a[1] * s, a[2] * s];
const dot = (a: V3, b: V3): number => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const norm = (a: V3): V3 => mul(a, 1 / Math.hypot(...a));

function qmul(a: Q, b: Q): Q {
  const [ax, ay, az, aw] = a, [bx, by, bz, bw] = b;
  return [aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz];
}
const qinv = (q: Q): Q => [-q[0], -q[1], -q[2], q[3]];
function qrot(q: Q, v: V3): V3 {
  const r = qmul(qmul(q, [v[0], v[1], v[2], 0]), qinv(q));
  return [r[0], r[1], r[2]];
}
/** The shortest rotation taking unit a onto unit b. */
function qbetween(a: V3, b: V3): Q {
  const c = cross(a, b), d = dot(a, b);
  if (d < -0.999999) {
    const axis = norm(Math.abs(a[0]) < 0.9 ? cross(a, [1, 0, 0]) : cross(a, [0, 1, 0]));
    return [axis[0], axis[1], axis[2], 0];
  }
  const q: Q = [c[0], c[1], c[2], 1 + d];
  const l = Math.hypot(...q);
  return [q[0] / l, q[1] / l, q[2] / l, q[3] / l];
}
const qaxis = (axis: V3, degrees: number): Q => {
  const h = (degrees * Math.PI) / 360;
  const s = Math.sin(h);
  return [axis[0] * s, axis[1] * s, axis[2] * s, Math.cos(h)];
};

/** Column-major 4x4 of rotation q then translation t, and its inverse. */
function matrix(q: Q, t: V3): number[] {
  const x = qrot(q, [1, 0, 0]), y = qrot(q, [0, 1, 0]), z = qrot(q, [0, 0, 1]);
  return [...x, 0, ...y, 0, ...z, 0, ...t, 1];
}
function inverseMatrix(q: Q, t: V3): number[] {
  const qi = qinv(q);
  return matrix(qi, mul(qrot(qi, t), -1));
}

export interface RigOptions {
  /** Height of the whole character in metres. */
  height?: number;
  /** Turn about glTF +Y, in degrees, applied to everything. */
  yawDegrees?: number;
  /** Arms horizontal instead of 45 degrees down. */
  tPose?: boolean;
  /** Upper and lower arm length, as a multiple of the reference's. */
  armScale?: number;
  /** Bone frames whose +Y runs to the bone's child, instead of the world axes. */
  limbFrames?: boolean;
  /** Twist and IK bones, which only the reference has. */
  extraBones?: boolean;
  /** Prepended to every bone name, to make a rig whose names do not match. */
  namePrefix?: string;
  /** Body and arms as two mesh nodes instead of one. */
  splitNodes?: boolean;
  /** Cut each face of every box into a grid of this many quads a side (default 1, one quad). */
  subdivisions?: number;
}

export const ARM_LENGTH = { upper: 0.28, lower: 0.26 };

/** The reference skeleton at 1.8 m, facing +Z, before any option is applied. */
function skeleton(o: RigOptions): BoneDef[] {
  const k = o.armScale ?? 1;
  const down = o.tPose ? 0 : Math.SQRT1_2;
  const out = o.tPose ? 1 : Math.SQRT1_2;
  const bones: BoneDef[] = [
    { name: "root", parent: null, at: [0, 0, 0] },
    { name: "pelvis", parent: "root", at: [0, 0.95, 0] },
    { name: "spine_01", parent: "pelvis", at: [0, 1.05, 0] },
    { name: "spine_02", parent: "spine_01", at: [0, 1.2, 0] },
    { name: "spine_03", parent: "spine_02", at: [0, 1.35, 0] },
    { name: "neck_01", parent: "spine_03", at: [0, 1.5, 0] },
    { name: "head", parent: "neck_01", at: [0, 1.6, 0] },
  ];
  for (const [side, sx] of [["l", 1], ["r", -1]] as const) {
    const shoulder: V3 = [0.17 * sx, 1.43, 0];
    const elbow = add(shoulder, [out * ARM_LENGTH.upper * k * sx, -down * ARM_LENGTH.upper * k, 0]);
    const wrist = add(elbow, [out * ARM_LENGTH.lower * k * sx, -down * ARM_LENGTH.lower * k, 0]);
    bones.push(
      { name: `clavicle_${side}`, parent: "spine_03", at: [0.04 * sx, 1.45, 0.02] },
      { name: `upperarm_${side}`, parent: `clavicle_${side}`, at: shoulder },
      { name: `lowerarm_${side}`, parent: `upperarm_${side}`, at: elbow },
      { name: `hand_${side}`, parent: `lowerarm_${side}`, at: wrist },
      { name: `thigh_${side}`, parent: "pelvis", at: [0.1 * sx, 0.9, 0] },
      { name: `calf_${side}`, parent: `thigh_${side}`, at: [0.1 * sx, 0.5, 0.01] },
      { name: `foot_${side}`, parent: `calf_${side}`, at: [0.1 * sx, 0.08, 0] },
      { name: `ball_${side}`, parent: `foot_${side}`, at: [0.1 * sx, 0.02, 0.12] },
    );
    if (o.extraBones) {
      bones.push(
        { name: `upperarm_twist_01_${side}`, parent: `upperarm_${side}`, at: add(mul(shoulder, 0.5), mul(elbow, 0.5)) },
        { name: `lowerarm_twist_01_${side}`, parent: `lowerarm_${side}`, at: add(mul(elbow, 1 / 3), mul(wrist, 2 / 3)) },
      );
    }
  }
  if (o.extraBones) {
    const at = (n: string): V3 => bones.find((b) => b.name === n)!.at;
    bones.push(
      { name: "ik_foot_root", parent: "root", at: [0, 0, 0] },
      { name: "ik_foot_l", parent: "ik_foot_root", at: at("foot_l") },
      { name: "ik_foot_r", parent: "ik_foot_root", at: at("foot_r") },
      { name: "ik_hand_root", parent: "root", at: [0, 0, 0] },
      { name: "ik_hand_r", parent: "ik_hand_root", at: at("hand_r") },
    );
  }
  return bones;
}

/** Body parts: a box around the segment from a bone to a point, its bone, its node. */
function parts(bones: BoneDef[]): Array<{ bone: string; a: V3; b: V3; r: number; node: "Body" | "Arms" }> {
  const at = (n: string): V3 => bones.find((x) => x.name === n)!.at;
  const list: Array<{ bone: string; a: V3; b: V3; r: number; node: "Body" | "Arms" }> = [
    { bone: "pelvis", a: [0, 0.86, 0], b: at("spine_01"), r: 0.15, node: "Body" },
    { bone: "spine_01", a: at("spine_01"), b: at("spine_02"), r: 0.14, node: "Body" },
    { bone: "spine_02", a: at("spine_02"), b: at("spine_03"), r: 0.15, node: "Body" },
    { bone: "spine_03", a: at("spine_03"), b: at("neck_01"), r: 0.16, node: "Body" },
    { bone: "neck_01", a: at("neck_01"), b: at("head"), r: 0.05, node: "Body" },
    { bone: "head", a: at("head"), b: [0, 1.8, 0], r: 0.1, node: "Body" },
  ];
  for (const s of ["l", "r"]) {
    list.push(
      { bone: `upperarm_${s}`, a: at(`upperarm_${s}`), b: at(`lowerarm_${s}`), r: 0.045, node: "Arms" },
      { bone: `lowerarm_${s}`, a: at(`lowerarm_${s}`), b: at(`hand_${s}`), r: 0.04, node: "Arms" },
      { bone: `hand_${s}`, a: at(`hand_${s}`), b: add(at(`hand_${s}`), mul(norm(sub(at(`hand_${s}`), at(`lowerarm_${s}`))), 0.12)), r: 0.035, node: "Arms" },
      { bone: `thigh_${s}`, a: at(`thigh_${s}`), b: at(`calf_${s}`), r: 0.07, node: "Body" },
      { bone: `calf_${s}`, a: at(`calf_${s}`), b: at(`foot_${s}`), r: 0.055, node: "Body" },
      { bone: `foot_${s}`, a: [at(`foot_${s}`)[0], 0.045, -0.04], b: [at(`foot_${s}`)[0], 0.045, 0.16], r: 0.045, node: "Body" },
    );
  }
  return list;
}

/** A box around segment a-b, r from its axis on every side, as 8 corners and 12 outward triangles. */
function segmentBox(a: V3, b: V3, r: number): { corners: V3[]; triangles: number[]; faces: number[][] } {
  const axis = norm(sub(b, a));
  const u = norm(cross(axis, Math.abs(axis[1]) < 0.9 ? [0, 1, 0] : [1, 0, 0]));
  const v = cross(axis, u);
  const corners: V3[] = [];
  for (const end of [a, b]) {
    for (const [su, sv] of [[-1, -1], [1, -1], [1, 1], [-1, 1]]) corners.push(add(end, add(mul(u, su * r), mul(v, sv * r))));
  }
  // Faces wound so their normals point away from the axis; flipped together if needed below.
  const quads = [[0, 3, 2, 1], [4, 5, 6, 7], [0, 1, 5, 4], [1, 2, 6, 5], [2, 3, 7, 6], [3, 0, 4, 7]];
  const triangles: number[] = [];
  const faces: number[][] = [];
  const centre = mul(add(a, b), 0.5);
  for (const [p, q, s, t] of quads) {
    const n = cross(sub(corners[q], corners[p]), sub(corners[s], corners[p]));
    const out = dot(n, sub(corners[p], centre)) > 0;
    triangles.push(...(out ? [p, q, s, p, s, t] : [p, s, q, p, t, s]));
    faces.push(out ? [p, q, s, t] : [p, t, s, q]);
  }
  return { corners, triangles, faces };
}

/** The box with each face cut into a grid of n by n quads, its shared edges welded, for a mesh dense enough to reduce. */
function subdivideBox(box: { corners: V3[]; triangles: number[]; faces: number[][] }, n: number): { corners: V3[]; triangles: number[] } {
  if (n <= 1) return box;
  const corners: V3[] = [];
  const ids = new Map<string, number>();
  const vertex = (v: V3): number => {
    const key = v.map((c) => c.toFixed(6)).join(",");
    let id = ids.get(key);
    if (id === undefined) { id = corners.length; corners.push(v); ids.set(key, id); }
    return id;
  };
  const triangles: number[] = [];
  // Each face p-q-s-t is wound outward, so its grid quads keep the same winding.
  for (const face of box.faces) {
    const [p, q, s, t] = face.map((i) => box.corners[i]);
    const at = (i: number, j: number): number => {
      const a = add(mul(p, 1 - i / n), mul(q, i / n));
      const b = add(mul(t, 1 - i / n), mul(s, i / n));
      return vertex(add(mul(a, 1 - j / n), mul(b, j / n)));
    };
    for (let i = 0; i < n; ++i) {
      for (let j = 0; j < n; ++j) {
        const v00 = at(i, j), v10 = at(i + 1, j), v11 = at(i + 1, j + 1), v01 = at(i, j + 1);
        triangles.push(v00, v10, v11, v00, v11, v01);
      }
    }
  }
  return { corners, triangles };
}

/** Writes a rig to a .glb in dir and returns its path. */
export function writeRigGlb(name: string, options: RigOptions = {}, dir: string = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-rig-"))): string {
  const scale = (options.height ?? 1.8) / 1.8;
  const turn = qaxis([0, 1, 0], options.yawDegrees ?? 0);
  const place = (p: V3): V3 => qrot(turn, mul(p, scale));
  const prefix = options.namePrefix ?? "";
  const defs = skeleton(options);
  const names = defs.map((d) => d.name);
  const index = new Map(names.map((n, i) => [n, i]));
  const at = defs.map((d) => place(d.at));

  // Global bone frames: the world axes, or +Y along the limb toward the first child.
  const frames: Q[] = defs.map((d, i) => {
    if (!options.limbFrames) return turn;
    const child = defs.findIndex((c) => c.parent === d.name);
    if (child < 0) return turn;
    const dir = sub(at[child], at[i]);
    return Math.hypot(...dir) < 1e-6 ? turn : qbetween([0, 1, 0], norm(dir));
  });

  const nodeNames = options.splitNodes ? ["Body", "Arms"] : ["Character"];
  const prims = nodeNames.map(() => ({ positions: [] as V3[], joints: [] as number[], indices: [] as number[] }));
  for (const part of parts(defs)) {
    const prim = prims[options.splitNodes ? (part.node === "Body" ? 0 : 1) : 0];
    const box = subdivideBox(segmentBox(part.a, part.b, part.r), options.subdivisions ?? 1);
    const base = prim.positions.length;
    for (const c of box.corners) {
      prim.positions.push(place(c));
      prim.joints.push(index.get(part.bone)!);
    }
    for (const t of box.triangles) prim.indices.push(base + t);
  }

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

  const meshes = prims.map((p, m) => {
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
    p.joints.forEach((j, i) => {
      joints.writeUInt16LE(j, i * 8);
      weights.writeFloatLE(1, i * 16);
    });
    const idx = Buffer.alloc(p.indices.length * 4);
    p.indices.forEach((v, i) => idx.writeUInt32LE(v, i * 4));
    return {
      name: nodeNames[m],
      primitives: [{
        attributes: {
          POSITION: accessor({ bufferView: push(pos, 34962), componentType: 5126, count: p.positions.length, type: "VEC3", min, max }),
          JOINTS_0: accessor({ bufferView: push(joints, 34962), componentType: 5123, count: p.positions.length, type: "VEC4" }),
          WEIGHTS_0: accessor({ bufferView: push(weights, 34962), componentType: 5126, count: p.positions.length, type: "VEC4" }),
        },
        indices: accessor({ bufferView: push(idx, 34963), componentType: 5125, count: p.indices.length, type: "SCALAR" }),
        material: m,
      }],
    };
  });

  const ibm = Buffer.alloc(defs.length * 64);
  defs.forEach((_, i) => inverseMatrix(frames[i], at[i]).forEach((v, k) => ibm.writeFloatLE(v, i * 64 + k * 4)));
  const ibmAccessor = accessor({ bufferView: push(ibm), componentType: 5126, count: defs.length, type: "MAT4" });

  const nodes: Json[] = defs.map((d, i) => {
    const parent = d.parent === null ? -1 : index.get(d.parent)!;
    const parentFrame: Q = parent < 0 ? [0, 0, 0, 1] : frames[parent];
    const parentAt: V3 = parent < 0 ? [0, 0, 0] : at[parent];
    const children = defs.map((c, j) => (c.parent === d.name ? j : -1)).filter((j) => j >= 0);
    return {
      name: prefix + d.name,
      translation: qrot(qinv(parentFrame), sub(at[i], parentAt)),
      rotation: qmul(qinv(parentFrame), frames[i]),
      ...(children.length ? { children } : {}),
    };
  });
  const meshNodes = nodeNames.map((n, m) => nodes.push({ name: n, mesh: m, skin: 0 }) - 1);

  const gltf = {
    asset: { version: "2.0", generator: "ue-mcp live test fixture" },
    scene: 0,
    scenes: [{ nodes: [0, ...meshNodes] }],
    nodes,
    meshes,
    skins: [{ joints: defs.map((_, i) => i), inverseBindMatrices: ibmAccessor, skeleton: 0 }],
    materials: nodeNames.map((n, m) => ({ name: `M_${n}`, pbrMetallicRoughness: { baseColorFactor: [0.5 + 0.3 * m, 0.5, 0.5, 1], metallicFactor: 0, roughnessFactor: 1 } })),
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
  const file = path.join(dir, `${name}.glb`);
  fs.writeFileSync(file, Buffer.concat([header, chunk(0x4e4f534a, json), chunk(0x004e4942, bin)]));
  return file;
}

/** The foreign variant of the reference: what a generated or bought character differs by. */
export const FOREIGN: RigOptions = { height: 1.0, yawDegrees: 90, tPose: true, armScale: 1.15, limbFrames: true };
/** The reference rig, with twist and IK bones. */
export const REFERENCE: RigOptions = { extraBones: true };
