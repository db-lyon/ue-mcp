import { describe, expect, it } from "vitest";
import { deepFreeze, mergePluginConfig, pluginOverrides } from "../../src/extensions/plugin-settings.js";

describe("mergePluginConfig", () => {
  it("merges objects deeply with the project over the plugin defaults", () => {
    expect(mergePluginConfig({ a: { x: 1, y: 2 }, b: 1 }, { a: { y: 9, z: 3 } })).toEqual({ a: { x: 1, y: 9, z: 3 }, b: 1 });
  });

  it("replaces arrays and scalars", () => {
    expect(mergePluginConfig({ t: [1, 2], s: "a", o: { k: 1 } }, { t: [3], s: "b", o: "flat" })).toEqual({ t: [3], s: "b", o: "flat" });
  });

  it("deletes a key whose override is null, at any depth", () => {
    expect(mergePluginConfig({ a: 1, n: { b: 2, c: 3 } }, { a: null, n: { b: null } })).toEqual({ n: { c: 3 } });
  });

  it("never changes its inputs or shares structure with them", () => {
    const defaults = { n: { v: [1] } };
    const merged = mergePluginConfig(defaults, { n: { w: 1 } });
    (merged.n as { v: number[] }).v.push(2);
    expect(defaults).toEqual({ n: { v: [1] } });
  });

  it("answers the defaults alone, or nothing at all", () => {
    expect(mergePluginConfig({ a: 1 }, undefined)).toEqual({ a: 1 });
    expect(mergePluginConfig(undefined, undefined)).toEqual({});
  });
});

describe("pluginOverrides", () => {
  it("keeps groups out of the settings", () => {
    expect(pluginOverrides({ groups: { g: false }, model: "v3" })).toEqual({ model: "v3" });
  });
});

describe("deepFreeze", () => {
  it("freezes nested objects", () => {
    expect(Object.isFrozen(deepFreeze({ x: { y: 1 } }).x)).toBe(true);
  });
});
