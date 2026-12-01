import { describe, expect, it } from "vitest";
import { assetTool } from "../../src/tools/asset.js";
import { handlerSpecs } from "../../src/tools/specs/asset.generated.js";
import { assignClothingArgs, judgeClothBinding, verifyEpicClothBinding } from "../../src/tools/cloth-bind-verify.js";
import type { ToolContext } from "../../src/surface/tool-types.js";

describe("asset cloth section binding (#1139)", () => {
  it("routes bind and unbind to their bridge handlers", () => {
    const bind = assetTool.actions.bind_cloth_to_section;
    const unbind = assetTool.actions.unbind_cloth_from_section;
    expect(bind.kind === "bridge" && bind.bridge).toBe("bind_cloth_to_section");
    expect(unbind.kind === "bridge" && unbind.bridge).toBe("unbind_cloth_from_section");
    expect(bind.effect).toBe("mutate");
    expect(unbind.effect).toBe("mutate");
  });

  it("documents and forwards the section address", () => {
    const params = (assetTool.actions.bind_cloth_to_section.paramSpec ?? []).map((p) => p.name);
    expect(params).toEqual(expect.arrayContaining(["skeletalMeshPath", "lodIndex", "sectionIndex", "clothingAsset", "assetLodIndex"]));

    // #1057: both handlers declare the section address themselves, and the
    // actions forward the bag as sent.
    expect(assetTool.actions.bind_cloth_to_section.mapParams).toBeUndefined();
    expect(assetTool.actions.unbind_cloth_from_section.mapParams).toBeUndefined();
    const required = (method: string) =>
      handlerSpecs[method].params.filter((p) => p.required).map((p) => p.name);
    expect(required("bind_cloth_to_section")).toEqual(["skeletalMeshPath", "lodIndex", "sectionIndex"]);
    expect(required("unbind_cloth_from_section")).toEqual(["skeletalMeshPath", "lodIndex", "sectionIndex"]);
  });

  it("accepts a LOD 0 section address in the schema", () => {
    expect(assetTool.schema.lodIndex.safeParse(0).success).toBe(true);
    expect(assetTool.schema.sectionIndex.safeParse(0).success).toBe(true);
    expect(assetTool.schema.assetLodIndex.safeParse(-1).success).toBe(false);
  });
});

describe("epic_assign_clothing_to_section is read back (#2169)", () => {
  const envelope = {
    toolset: "ChaosClothAssetToolset.ChaosClothAssetToolset",
    tool: "ChaosClothAssetToolset.ChaosClothAssetToolset.AssignClothingToSection",
    input: { skeletalMeshPath: "/Game/SK_Coat", clothingAssetName: "Cloth_0", lodIndex: 0, sectionIndex: 1, clothingLodIndex: 0 },
  };
  const ctxReading = (read: unknown) => {
    const calls: Array<{ method: string; params: unknown }> = [];
    const ctx = { bridge: { call: async (method: string, params: unknown) => { calls.push({ method, params }); return read; } } };
    return { ctx: ctx as unknown as ToolContext, calls };
  };
  const readWith = (section: Record<string, unknown>, lodMap: number[]) => ({
    success: true,
    sections: [{ lodIndex: 0, sectionIndex: 0, usesCloth: false, clothingAsset: null }, { lodIndex: 0, sectionIndex: 1, ...section }],
    clothingAssets: [{ name: "Cloth_0", bound: section.usesCloth === true, lodMap }],
  });

  it("carries the followUp on the wrapped action", () => {
    const spec = assetTool.actions.epic_assign_clothing_to_section;
    expect(spec.kind === "bridge" && typeof spec.followUp).toBe("function");
    expect(spec.description).toContain("cloth_bind_not_applied");
  });

  it("reads the wrapped tool's arguments out of the call_tool envelope", () => {
    expect(assignClothingArgs(envelope)).toEqual(envelope.input);
    expect(assignClothingArgs({ inputJson: JSON.stringify(envelope.input) })?.sectionIndex).toBe(1);
    expect(assignClothingArgs({ input: { skeletalMeshPath: "/Game/SK" } })).toBeUndefined();
  });

  it("turns a success that left the section unbound into cloth_bind_not_applied", async () => {
    const { ctx, calls } = ctxReading(readWith({ usesCloth: false, clothingAsset: null }, [0]));
    const out = await verifyEpicClothBinding(ctx, envelope, { success: true }) as Record<string, unknown>;
    expect(calls).toEqual([{ method: "read_cloth_data", params: { skeletalMeshPath: "/Game/SK_Coat" } }]);
    expect(out.success).toBe(false);
    expect(out.errorCode).toBe("cloth_bind_not_applied");
    expect(String(out.error)).toContain("LodMap is (0)");
    expect(String(out.error)).toContain("bind_cloth_to_section");
  });

  it("passes a verified binding through with the verification attached", async () => {
    const { ctx } = ctxReading(readWith({ usesCloth: true, clothingAsset: "Cloth_0", assetLodIndex: 0 }, [0]));
    const out = await verifyEpicClothBinding(ctx, envelope, { success: true, note: "ok" }) as Record<string, unknown>;
    expect(out.success).toBe(true);
    expect(out.note).toBe("ok");
    expect((out.verification as Record<string, unknown>).verified).toBe(true);
  });

  it("leaves a failed call alone and never reads the mesh", async () => {
    const { ctx, calls } = ctxReading({});
    const failed = { success: false, error: "no such mesh" };
    expect(await verifyEpicClothBinding(ctx, envelope, failed)).toBe(failed);
    expect(calls).toHaveLength(0);
  });

  it("flags a binding to the wrong clothing LOD", () => {
    const verdict = judgeClothBinding(envelope.input, readWith({ usesCloth: true, clothingAsset: "Cloth_0", assetLodIndex: 1 }, [1]));
    expect(verdict.verified).toBe(false);
  });
});
