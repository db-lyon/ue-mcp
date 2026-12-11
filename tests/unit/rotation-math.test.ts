/**
 * level(rotation_math) follows the engine's rotator conventions (#2230).
 * Expected values are what FRotator, FQuat and UKismetMathLibrary return.
 */
import { describe, expect, it } from "vitest";
import {
  composeRotators,
  invertRotator,
  makeRotFromX,
  quatToRotator,
  rotateVector,
  rotationMath,
  rotatorToQuat,
  unrotateVector,
} from "../../src/tools/level/rotation-math.js";
import { levelTool } from "../../src/tools/level.js";

const close = (a: number, b: number, eps = 1e-4) => expect(Math.abs(a - b)).toBeLessThan(eps);

describe("rotation math (#2230)", () => {
  it("rotates +X by yaw 90 onto +Y, and pitch 90 onto +Z", () => {
    const y = rotateVector({ pitch: 0, yaw: 90, roll: 0 }, { x: 1, y: 0, z: 0 });
    close(y.x, 0); close(y.y, 1); close(y.z, 0);
    const z = rotateVector({ pitch: 90, yaw: 0, roll: 0 }, { x: 1, y: 0, z: 0 });
    close(z.x, 0); close(z.z, 1);
  });

  it("round-trips a rotator through its quaternion", () => {
    const r = { pitch: 34.5, yaw: -134.55, roll: 42.31 };
    const back = quatToRotator(rotatorToQuat(r));
    close(back.pitch, r.pitch); close(back.yaw, r.yaw); close(back.roll, r.roll);
  });

  it("inverts: unrotate equals rotate by the inverse, and composing with the inverse is identity", () => {
    const r = { pitch: 84.47, yaw: -134.55, roll: 42.31 };
    const d = { x: 0.908, y: 0, z: -0.418 };
    const a = rotateVector(invertRotator(r), d);
    const b = unrotateVector(r, d);
    close(a.x, b.x); close(a.y, b.y); close(a.z, b.z);
    const back = rotateVector(r, b);
    close(back.x, d.x); close(back.y, d.y); close(back.z, d.z);
    const id = composeRotators(r, invertRotator(r));
    close(id.pitch, 0); close(id.yaw, 0); close(id.roll, 0);
  });

  it("composes A first, then B, as ComposeRotators", () => {
    // Pitch up 90, then yaw 90: +X goes to +Z and stays there.
    const c = composeRotators({ pitch: 90, yaw: 0, roll: 0 }, { pitch: 0, yaw: 90, roll: 0 });
    const v = rotateVector(c, { x: 1, y: 0, z: 0 });
    close(v.z, 1);
    // Yaw 90 then pitch about the world Y axis: +X goes to +Y first, which a world pitch leaves alone.
    const d = composeRotators({ pitch: 0, yaw: 90, roll: 0 }, { pitch: 90, yaw: 0, roll: 0 });
    const w = rotateVector(d, { x: 1, y: 0, z: 0 });
    close(w.y, 1);
  });

  it("builds a rotator from a direction with roll 0", () => {
    const r = makeRotFromX({ x: 1, y: 1, z: Math.SQRT2 });
    close(r.yaw, 45); close(r.pitch, 45); expect(r.roll).toBe(0);
  });

  it("answers through the action, with look_at, to_local and to_world agreeing", async () => {
    const look = rotationMath({ op: "look_at", from: [0, 0, 0], to: { x: 0, y: 10, z: 0 } });
    expect(look).toMatchObject({ rotator: { pitch: 0, yaw: 90, roll: 0 }, distance: 10 });
    const transform = { location: { x: 100, y: 0, z: 0 }, rotation: { pitch: 0, yaw: 90, roll: 0 }, scale: { x: 2, y: 2, z: 2 } };
    const local = rotationMath({ op: "to_local", transform, location: { x: 100, y: 20, z: 0 } }) as { location: { x: number; y: number; z: number } };
    expect(local.location).toEqual({ x: 10, y: 0, z: 0 });
    const world = rotationMath({ op: "to_world", transform, location: local.location }) as { location: unknown };
    expect(world.location).toEqual({ x: 100, y: 20, z: 0 });
    const action = levelTool.actions.rotation_math;
    expect(action.offline).toBeTruthy();
    const out = await action.handler!({} as never, { op: "invert", rotator: { yaw: 30 } });
    expect(out).toMatchObject({ rotator: { pitch: 0, yaw: -30, roll: 0 } });
  });

  it("names the parameter it needs", () => {
    expect(() => rotationMath({ op: "nope" })).toThrow(/op/);
    expect(() => rotationMath({ op: "rotate_vector", rotator: [0, 0, 0] })).toThrow(/vector/);
    expect(() => rotationMath({ op: "compose", rotators: [[0, 0, 0]] })).toThrow(/two or more/);
  });
});
