// @live-editor render
/**
 * animation(render_pose) renders skeletal meshes in a preview world (#1821, #2212): two copies of the engine's
 * SkeletalCube side by side, each in its own flat colour, from two named views, with a bone rotation applied.
 * The PNGs are decoded and the flat colours looked for in the pixels, so a blank or default-material image fails.
 * Nothing in the open level is touched.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { decodePng } from "../../src/core/png.js";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

const MESH = "/Engine/EngineMeshes/SkeletalCube.SkeletalCube";
let bridge: EditorBridge;
let out = "";

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

/** How many pixels are close to the colour, as a share of the image. */
function share(file: string, rgb: [number, number, number], tolerance = 40): number {
  const img = decodePng(fs.readFileSync(file));
  let hits = 0;
  for (let i = 0; i < img.data.length; i += 4) {
    if (Math.abs(img.data[i] - rgb[0]) < tolerance && Math.abs(img.data[i + 1] - rgb[1]) < tolerance && Math.abs(img.data[i + 2] - rgb[2]) < tolerance) hits++;
  }
  return hits / (img.width * img.height);
}

beforeAll(async () => {
  bridge = await getBridge();
  out = fs.mkdtempSync(path.join(os.tmpdir(), "uemcp-render-pose-"));
}, 60_000);

afterAll(() => {
  fs.rmSync(out, { recursive: true, force: true });
  if (bridge) disconnectBridge();
});

describe("render_pose (#1821)", () => {
  it("renders two meshes in their own flat colours, unlit, from two views", async () => {
    const r = await call("render_pose", {
      meshes: [
        // The SkeletalCube is 25 cm across; 40 cm apart keeps each one a real share of the frame.
        { meshPath: MESH, color: { r: 255, g: 0, b: 0 }, location: { x: -20, y: 0, z: 0 } },
        { meshPath: MESH, color: { r: 0, g: 0, b: 255 }, location: { x: 20, y: 0, z: 0 } },
      ],
      views: ["front", "left"],
      shading: "unlit",
      resolution: 256,
      outputDir: out,
      filePrefix: "cubes",
    });
    expect(r.imageCount).toBe(2);
    const images = r.images as Json[];
    expect(images.map((i) => i.view)).toEqual(["front", "left"]);
    for (const image of images) expect(fs.existsSync(String(image.file))).toBe(true);
    // From the front both cubes show side by side; red and blue each cover a real part of the frame.
    const front = String(images[0].file);
    expect(share(front, [255, 0, 0])).toBeGreaterThan(0.02);
    expect(share(front, [0, 0, 255])).toBeGreaterThan(0.02);
  }, 180_000);

  it("frames a height band and names a bone missing from the mesh", async () => {
    const whole = await call("render_pose", { meshes: [{ meshPath: MESH }], outputDir: out, resolution: 128, filePrefix: "whole" });
    // The lower half of whatever the whole render framed, wherever the mesh's pivot puts it.
    const framed = (whole.images as Json[])[0].framedBounds as { min: { z: number }; max: { z: number } };
    const band = await call("render_pose", {
      meshes: [{ meshPath: MESH }], outputDir: out, resolution: 128, filePrefix: "band", frameZMax: (framed.min.z + framed.max.z) / 2,
      boneRotations: { NoSuchBone: { pitch: 0, yaw: 45, roll: 0 } },
    });
    const wholeWidth = Number((whole.images as Json[])[0].frameWidthCm);
    const bandWidth = Number((band.images as Json[])[0].frameWidthCm);
    expect(bandWidth).toBeGreaterThan(0);
    expect(bandWidth).toBeLessThanOrEqual(wholeWidth + 0.01);
    expect(band.bonesNotOnEveryMesh).toEqual(["NoSuchBone"]);
  }, 180_000);

  it("refuses an unknown view by name", async () => {
    const r = await callBridge(bridge, "render_pose", { meshes: [{ meshPath: MESH }], outputDir: out, views: ["sideways"] });
    expect(succeeded(r)).toBe(false);
    expect(JSON.stringify(r.result ?? r.error)).toContain("sideways");
  });
});
