// @session independent: Pure rotation arithmetic in this process; no editor and no session state.
/**
 * level(rotation_math): the rotator and transform arithmetic Blueprint has as
 * nodes and Unreal Python lacks (#2230). unreal.MathLibrary has no
 * invert_rotator or rotate_vector, and the static-function route cannot find
 * the KismetMathLibrary ones, so socket and attachment math meant raw Python.
 *
 * Every formula follows the engine's own: FRotator::Quaternion, FQuat::Rotator,
 * FQuat::RotateVector, UKismetMathLibrary::ComposeRotators (B applied after A)
 * and FRotationMatrix::MakeFromX, so results match what the editor computes.
 */
import { McpError, ErrorCode } from "../../core/errors.js";
import type { ActionSpec } from "../../surface/tool-types.js";

export interface Rotator { pitch: number; yaw: number; roll: number }
export interface Vec3 { x: number; y: number; z: number }
interface Quat { x: number; y: number; z: number; w: number }

const DEG = Math.PI / 180;

export function rotatorToQuat(r: Rotator): Quat {
  const half = DEG / 2;
  const sp = Math.sin(r.pitch * half), cp = Math.cos(r.pitch * half);
  const sy = Math.sin(r.yaw * half), cy = Math.cos(r.yaw * half);
  const sr = Math.sin(r.roll * half), cr = Math.cos(r.roll * half);
  return {
    x: cr * sp * sy - sr * cp * cy,
    y: -cr * sp * cy - sr * cp * sy,
    z: cr * cp * sy - sr * sp * cy,
    w: cr * cp * cy + sr * sp * sy,
  };
}

function normalizeAxis(angle: number): number {
  let a = angle % 360;
  if (a > 180) a -= 360;
  else if (a <= -180) a += 360;
  return a;
}

export function quatToRotator(q: Quat): Rotator {
  const singularity = q.z * q.x - q.w * q.y;
  const yawY = 2 * (q.w * q.z + q.x * q.y);
  const yawX = 1 - 2 * (q.y * q.y + q.z * q.z);
  const threshold = 0.4999995;
  const yaw = Math.atan2(yawY, yawX) / DEG;
  if (singularity < -threshold) {
    return { pitch: -90, yaw, roll: normalizeAxis(-yaw - 2 * Math.atan2(q.x, q.w) / DEG) };
  }
  if (singularity > threshold) {
    return { pitch: 90, yaw, roll: normalizeAxis(yaw - 2 * Math.atan2(q.x, q.w) / DEG) };
  }
  return {
    pitch: Math.asin(2 * singularity) / DEG,
    yaw,
    roll: Math.atan2(-2 * (q.w * q.x + q.y * q.z), 1 - 2 * (q.x * q.x + q.y * q.y)) / DEG,
  };
}

function mul(a: Quat, b: Quat): Quat {
  return {
    x: a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
    y: a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
    z: a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
    w: a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
  };
}

const conjugate = (q: Quat): Quat => ({ x: -q.x, y: -q.y, z: -q.z, w: q.w });

function rotate(q: Quat, v: Vec3): Vec3 {
  const r = mul(mul(q, { ...v, w: 0 }), conjugate(q));
  return { x: r.x, y: r.y, z: r.z };
}

export const invertRotator = (r: Rotator): Rotator => quatToRotator(conjugate(rotatorToQuat(r)));
/** A then B, as UKismetMathLibrary::ComposeRotators. */
export const composeRotators = (a: Rotator, b: Rotator): Rotator => quatToRotator(mul(rotatorToQuat(b), rotatorToQuat(a)));
export const rotateVector = (r: Rotator, v: Vec3): Vec3 => rotate(rotatorToQuat(r), v);
export const unrotateVector = (r: Rotator, v: Vec3): Vec3 => rotate(conjugate(rotatorToQuat(r)), v);

export function makeRotFromX(v: Vec3): Rotator {
  if (Math.hypot(v.x, v.y, v.z) < 1e-8) throw new McpError(ErrorCode.INVALID_PARAMS, "'vector' is zero; a direction needs a length.");
  return { pitch: Math.atan2(v.z, Math.hypot(v.x, v.y)) / DEG, yaw: Math.atan2(v.y, v.x) / DEG, roll: 0 };
}

const sub = (a: Vec3, b: Vec3): Vec3 => ({ x: a.x - b.x, y: a.y - b.y, z: a.z - b.z });
const add = (a: Vec3, b: Vec3): Vec3 => ({ x: a.x + b.x, y: a.y + b.y, z: a.z + b.z });
const scale = (a: Vec3, s: Vec3): Vec3 => ({ x: a.x * s.x, y: a.y * s.y, z: a.z * s.z });

function num(v: unknown): number | undefined {
  return typeof v === "number" && Number.isFinite(v) ? v : undefined;
}

/** Accept {x,y,z}, [x,y,z] or {X,Y,Z}. */
function readVec(raw: unknown, name: string, fallback?: Vec3): Vec3 {
  if (raw === undefined || raw === null) {
    if (fallback) return fallback;
    throw new McpError(ErrorCode.INVALID_PARAMS, `'${name}' is required: {x, y, z} or [x, y, z].`);
  }
  const a = Array.isArray(raw) ? raw : undefined;
  const o = (a ? {} : raw) as Record<string, unknown>;
  const v = { x: num(a ? a[0] : o.x ?? o.X), y: num(a ? a[1] : o.y ?? o.Y), z: num(a ? a[2] : o.z ?? o.Z) };
  if (v.x === undefined || v.y === undefined || v.z === undefined) {
    throw new McpError(ErrorCode.INVALID_PARAMS, `'${name}' must be {x, y, z} or [x, y, z] with three numbers.`);
  }
  return v as Vec3;
}

/** Accept {pitch,yaw,roll} or [pitch,yaw,roll] (the engine's P, Y, R order). */
function readRot(raw: unknown, name: string, fallback?: Rotator): Rotator {
  if (raw === undefined || raw === null) {
    if (fallback) return fallback;
    throw new McpError(ErrorCode.INVALID_PARAMS, `'${name}' is required: {pitch, yaw, roll} or [pitch, yaw, roll].`);
  }
  const a = Array.isArray(raw) ? raw : undefined;
  const o = (a ? {} : raw) as Record<string, unknown>;
  const r = {
    pitch: num(a ? a[0] : o.pitch ?? o.Pitch) ?? 0,
    yaw: num(a ? a[1] : o.yaw ?? o.Yaw) ?? 0,
    roll: num(a ? a[2] : o.roll ?? o.Roll) ?? 0,
  };
  return r;
}

interface Transform { location: Vec3; rotation: Rotator; scale: Vec3 }

function readTransform(raw: unknown): Transform {
  if (!raw || typeof raw !== "object") {
    throw new McpError(ErrorCode.INVALID_PARAMS, "'transform' is required: {location, rotation, scale}, any part optional.");
  }
  const o = raw as Record<string, unknown>;
  return {
    location: readVec(o.location, "transform.location", { x: 0, y: 0, z: 0 }),
    rotation: readRot(o.rotation, "transform.rotation", { pitch: 0, yaw: 0, roll: 0 }),
    scale: readVec(o.scale, "transform.scale", { x: 1, y: 1, z: 1 }),
  };
}

const round = (n: number): number => (Math.abs(n) < 1e-9 ? 0 : Math.round(n * 1e6) / 1e6);
const outRot = (r: Rotator) => ({ pitch: round(r.pitch), yaw: round(r.yaw), roll: round(r.roll) });
const outVec = (v: Vec3) => ({ x: round(v.x), y: round(v.y), z: round(v.z) });

export const ROTATION_OPS = [
  "invert", "compose", "rotate_vector", "unrotate_vector", "make_rot_from_x", "look_at",
  "to_local", "to_world", "relative_rotation",
] as const;

export function rotationMath(p: Record<string, unknown>): Record<string, unknown> {
  const op = String(p.op ?? "");
  switch (op) {
    case "invert":
      return { op, rotator: outRot(invertRotator(readRot(p.rotator, "rotator"))) };
    case "compose": {
      const list = Array.isArray(p.rotators) ? p.rotators : undefined;
      if (!list || list.length < 2) throw new McpError(ErrorCode.INVALID_PARAMS, "'rotators' takes two or more rotators, applied in order (the first is applied first).");
      const result = list.map((r, i) => readRot(r, `rotators[${i}]`)).reduce((a, b) => composeRotators(a, b));
      return { op, rotator: outRot(result) };
    }
    case "rotate_vector":
      return { op, vector: outVec(rotateVector(readRot(p.rotator, "rotator"), readVec(p.vector, "vector"))) };
    case "unrotate_vector":
      return { op, vector: outVec(unrotateVector(readRot(p.rotator, "rotator"), readVec(p.vector, "vector"))) };
    case "make_rot_from_x":
      return { op, rotator: outRot(makeRotFromX(readVec(p.vector, "vector"))) };
    case "look_at": {
      const from = readVec(p.from, "from");
      const to = readVec(p.to, "to");
      return { op, rotator: outRot(makeRotFromX(sub(to, from))), distance: round(Math.hypot(to.x - from.x, to.y - from.y, to.z - from.z)) };
    }
    case "to_local": {
      // World to the transform's local space: a point (location) and/or a direction and/or a rotation.
      const t = readTransform(p.transform);
      const out: Record<string, unknown> = { op };
      if (p.location !== undefined) {
        const local = unrotateVector(t.rotation, sub(readVec(p.location, "location"), t.location));
        out.location = outVec({ x: local.x / (t.scale.x || 1), y: local.y / (t.scale.y || 1), z: local.z / (t.scale.z || 1) });
      }
      if (p.vector !== undefined) out.vector = outVec(unrotateVector(t.rotation, readVec(p.vector, "vector")));
      if (p.rotator !== undefined) out.rotator = outRot(composeRotators(readRot(p.rotator, "rotator"), invertRotator(t.rotation)));
      if (Object.keys(out).length === 1) throw new McpError(ErrorCode.INVALID_PARAMS, "to_local converts 'location', 'vector' or 'rotator'; pass at least one.");
      return out;
    }
    case "to_world": {
      const t = readTransform(p.transform);
      const out: Record<string, unknown> = { op };
      if (p.location !== undefined) out.location = outVec(add(t.location, rotateVector(t.rotation, scale(readVec(p.location, "location"), t.scale))));
      if (p.vector !== undefined) out.vector = outVec(rotateVector(t.rotation, readVec(p.vector, "vector")));
      if (p.rotator !== undefined) out.rotator = outRot(composeRotators(readRot(p.rotator, "rotator"), t.rotation));
      if (Object.keys(out).length === 1) throw new McpError(ErrorCode.INVALID_PARAMS, "to_world converts 'location', 'vector' or 'rotator'; pass at least one.");
      return out;
    }
    case "relative_rotation": {
      // The rotation that, applied under parent, gives the world rotation child: child = compose(relative, parent).
      const parent = readRot(p.parent, "parent");
      const child = readRot(p.child, "child");
      return { op, rotator: outRot(composeRotators(child, invertRotator(parent))) };
    }
    default:
      throw new McpError(ErrorCode.INVALID_PARAMS, `'op' must be one of ${ROTATION_OPS.join(", ")}.`);
  }
}

export const rotationMathAction: ActionSpec = {
  kind: "handler",
  effect: "read",
  offline: "Rotation arithmetic runs in this server process.",
  addressesServer: true,
  unjournaled: true,
  params: {
    required: ["op"],
    optional: ["rotator", "rotators", "vector", "from", "to", "transform", "location", "parent", "child"],
  },
  description:
    "Rotator and transform arithmetic with the engine's own conventions, the Blueprint math nodes Unreal Python lacks (no unreal.MathLibrary.invert_rotator or rotate_vector). "
    + "Rotators are {pitch, yaw, roll} in degrees (or [pitch, yaw, roll]), vectors {x, y, z} (or [x, y, z]). "
    + "op: invert (rotator), compose (rotators[], applied in order, as ComposeRotators(A, B) with A first), rotate_vector and unrotate_vector (rotator, vector), "
    + "make_rot_from_x (vector, roll 0), look_at (from, to: also returns distance), "
    + "to_local and to_world (transform {location, rotation, scale}, then any of location (a point), vector (a direction) and rotator), "
    + "relative_rotation (parent, child: the relative rotation that puts a child at that world rotation under that parent, as a socket or attachment offset). "
    + "Runs without an editor.",
  handler: async (_ctx, p: Record<string, unknown>) => rotationMath(p),
};
