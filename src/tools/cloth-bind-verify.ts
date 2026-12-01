// @session per-session: Reads the addressed editor's mesh back through the session bridge after a wrapped cloth bind.
/**
 * The check after asset(epic_assign_clothing_to_section) (#2169).
 *
 * Epic's AssignClothingToSection can answer success while the section stays
 * unbound, most often when the clothing asset's LodMap still maps the mesh LOD
 * from an earlier binding. The wrapped tool cannot be changed, so the server
 * reads the mesh back with read_cloth_data and turns an unbound section into an
 * error naming what it found. asset(bind_cloth_to_section) is the native route
 * that clears a stale LodMap entry itself and verifies in the editor.
 */
import type { ToolContext } from "../surface/tool-types.js";

type Json = Record<string, unknown>;

function objectOf(value: unknown): Json | undefined {
  if (value && typeof value === "object" && !Array.isArray(value)) return value as Json;
  if (typeof value === "string" && value.trim().startsWith("{")) {
    try {
      const parsed: unknown = JSON.parse(value);
      return parsed && typeof parsed === "object" && !Array.isArray(parsed) ? (parsed as Json) : undefined;
    } catch {
      return undefined;
    }
  }
  return undefined;
}

/** The wrapped tool's arguments, out of the call_tool envelope the bridge was sent. */
export function assignClothingArgs(params: Json): {
  skeletalMeshPath: string;
  clothingAssetName: string;
  lodIndex: number;
  sectionIndex: number;
  clothingLodIndex?: number;
} | undefined {
  const input = objectOf(params.input) ?? objectOf(params.inputJson) ?? params;
  const { skeletalMeshPath, clothingAssetName, lodIndex, sectionIndex, clothingLodIndex } = input;
  if (typeof skeletalMeshPath !== "string" || typeof clothingAssetName !== "string") return undefined;
  if (typeof lodIndex !== "number" || typeof sectionIndex !== "number") return undefined;
  return {
    skeletalMeshPath,
    clothingAssetName,
    lodIndex,
    sectionIndex,
    clothingLodIndex: typeof clothingLodIndex === "number" ? clothingLodIndex : undefined,
  };
}

/** The verdict on a read_cloth_data answer for the section the bind named. */
export function judgeClothBinding(
  args: NonNullable<ReturnType<typeof assignClothingArgs>>,
  read: Json,
): { verified: boolean; section: Json | null; lodMap?: unknown; bound?: unknown } {
  const sections = Array.isArray(read.sections) ? (read.sections as Json[]) : [];
  const section = sections.find((s) => s.lodIndex === args.lodIndex && s.sectionIndex === args.sectionIndex) ?? null;
  const assets = Array.isArray(read.clothingAssets) ? (read.clothingAssets as Json[]) : [];
  const asset = assets.find((a) => a.name === args.clothingAssetName);
  const verified = section !== null
    && section.usesCloth === true
    && section.clothingAsset === args.clothingAssetName
    && (args.clothingLodIndex === undefined || section.assetLodIndex === args.clothingLodIndex);
  return { verified, section, lodMap: asset?.lodMap, bound: asset?.bound };
}

export async function verifyEpicClothBinding(ctx: ToolContext, params: Json, answered: unknown): Promise<unknown> {
  const body = objectOf(answered);
  if (!body || body.success === false) return answered;
  const args = assignClothingArgs(params);
  if (!args) return answered;

  let read: Json | undefined;
  try {
    read = objectOf(await ctx.bridge.call("read_cloth_data", { skeletalMeshPath: args.skeletalMeshPath }));
  } catch (e) {
    const warnings = Array.isArray(body.warnings) ? [...body.warnings] : [];
    warnings.push(`The binding was not verified: read_cloth_data failed (${e instanceof Error ? e.message : String(e)}).`);
    return { ...body, verification: { verified: false }, warnings };
  }
  if (!read || read.success === false) {
    const warnings = Array.isArray(body.warnings) ? [...body.warnings] : [];
    warnings.push(`The binding was not verified: read_cloth_data answered ${String(read?.error ?? "nothing")}.`);
    return { ...body, verification: { verified: false }, warnings };
  }

  const verdict = judgeClothBinding(args, read);
  if (verdict.verified) return { ...body, verification: verdict };
  const found = verdict.section
    ? `usesCloth=${String(verdict.section.usesCloth)}, clothingAsset=${String(verdict.section.clothingAsset ?? "none")}`
    : "no such section";
  const lodMap = Array.isArray(verdict.lodMap) ? `(${verdict.lodMap.join(",")})` : "unknown";
  return {
    success: false,
    errorCode: "cloth_bind_not_applied",
    error:
      `The engine tool reported success, but LOD ${args.lodIndex} section ${args.sectionIndex} of ${args.skeletalMeshPath} `
      + `is not bound to '${args.clothingAssetName}': the section reads ${found}, and the clothing asset's LodMap is ${lodMap}. `
      + "A LodMap entry other than -1 for this LOD with no section bound is stale and blocks the bind. "
      + "asset(bind_cloth_to_section) with clothingAsset and assetLodIndex clears it, binds, and verifies the section.",
    epicResult: body,
    verification: verdict,
  };
}
