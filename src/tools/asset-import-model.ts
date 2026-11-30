// @session per-session: Runs inside the asset tool, which is cloned per session, and calls only the addressed editor's bridge.
/**
 * `asset(import_model)`: one call from a downloaded model file to a textured,
 * game-ready asset in the editor.
 *
 * A generation service (or a person) supplies the file; everything after the
 * file is on disk is the same whoever made it, so it lives here rather than in
 * each provider's plugin. The action composes the bridge actions that already
 * exist: import_skeletal_mesh or import_static_mesh to bring the file in,
 * set_nanite_settings for a static mesh, save_asset, then reads back what was
 * produced (get_mesh_info, get_skeleton_info, list_assets,
 * get_asset_dependencies) and places an actor when asked.
 *
 * The read-back is the point of the result. A grey mesh is still a mesh, so
 * anything a caller would expect and did not get (no material, a material with
 * no texture connected, an animation the file carried that did not come in) is
 * named under `warnings` rather than left for someone to notice in a viewport.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { McpError, ErrorCode } from "../core/errors.js";
import type { ParamSpec } from "../surface/handler-spec.js";
import type { HandlerActionSpec, ToolContext } from "../surface/tool-types.js";

type Json = Record<string, unknown>;
type Kind = "static" | "skeletal";

const MODEL_EXTENSIONS = [".glb", ".gltf", ".fbx"];

/** Imports of a large model, and its Nanite build, outlast the default bridge budget. */
const IMPORT_TIMEOUT_MS = 600_000;
const READ_TIMEOUT_MS = 60_000;

export const IMPORT_MODEL_PARAMS: readonly ParamSpec[] = [
  { name: "filePath", type: "string", required: true, description: "Model file on disk: .glb, .gltf or .fbx" },
  { name: "destination", type: "string", required: true, description: "Content folder to import into, such as /Game/Generated/Tripo" },
  { name: "name", type: "string", required: false, description: "Asset name (default: the file's base name, sanitized)" },
  { name: "kind", type: "string", required: false, enum: ["auto", "static", "skeletal"], default: "auto", description: "auto (default) imports a skeletal mesh when the file carries a skin or skeleton, otherwise a static mesh" },
  { name: "importMaterials", type: "boolean", required: false, default: true, description: "Import the file's materials (default true)" },
  { name: "importTextures", type: "boolean", required: false, default: true, description: "Import the textures those materials use (default true)" },
  { name: "importAnimations", type: "boolean", required: false, default: true, description: "Import the file's animations onto the new skeleton (default true; skeletal only)" },
  { name: "createPhysicsAsset", type: "boolean", required: false, default: true, description: "Create a PhysicsAsset for the skeletal mesh (default true; skeletal only)" },
  { name: "nanite", type: "boolean", required: false, default: true, description: "Enable Nanite on the static mesh (default true; ignored for a skeletal mesh)" },
  { name: "place", type: "boolean", required: false, default: false, description: "Spawn a StaticMeshActor or SkeletalMeshActor in the editor level (default false)" },
  { name: "location", type: "vec3", required: false, description: "World location of the placed actor (default origin)" },
  { name: "rotation", type: "rotator", required: false, description: "World rotation of the placed actor" },
  { name: "onConflict", type: "string", required: false, enum: ["skip", "replace", "error"], default: "skip", description: "When an asset already has the name: skip (default, import nothing and report it), replace (reimport over it) or error" },
  { name: "save", type: "boolean", required: false, default: true, description: "Save every imported asset (default true)" },
];

/** UE asset names take letters, digits and underscores. */
export function sanitizeModelAssetName(raw: string): string {
  const cleaned = raw.trim().replace(/[^A-Za-z0-9_]+/g, "_").replace(/_+/g, "_").replace(/^_+|_+$/g, "");
  if (!cleaned) return "Model";
  return /^[0-9]/.test(cleaned) ? `M_${cleaned}` : cleaned;
}

/** What the file says about itself before anything is imported. Undefined fields are unknown. */
export interface ModelProbe {
  skinned?: boolean;
  animations?: number;
  images?: number;
}

/** The JSON of a .gltf file or of a .glb's JSON chunk. */
function gltfJson(file: string, ext: string): Json | undefined {
  const bytes = fs.readFileSync(file);
  if (ext === ".gltf") return JSON.parse(bytes.toString("utf8")) as Json;
  // GLB: 12-byte header (magic "glTF", version, length), then chunks of
  // {length, type, data}; the first chunk is the JSON one.
  if (bytes.length < 20 || bytes.toString("ascii", 0, 4) !== "glTF") return undefined;
  const chunkLength = bytes.readUInt32LE(12);
  if (bytes.toString("ascii", 16, 20) !== "JSON" || 20 + chunkLength > bytes.length) return undefined;
  return JSON.parse(bytes.toString("utf8", 20, 20 + chunkLength)) as Json;
}

/**
 * An FBX names its skin deformers and skeleton nodes as plain strings in both
 * encodings: `"Skin"` and `"LimbNode"` in ASCII, and length-prefixed string
 * properties in binary (only array payloads are compressed). Finding either is
 * enough to say the file is rigged.
 */
function fbxProbe(file: string): ModelProbe {
  const bytes = fs.readFileSync(file);
  const binaryString = (s: string): Buffer => {
    const head = Buffer.alloc(5);
    head.write("S", 0, "ascii");
    head.writeUInt32LE(s.length, 1);
    return Buffer.concat([head, Buffer.from(s, "ascii")]);
  };
  const has = (s: string): boolean => bytes.includes(binaryString(s)) || bytes.includes(Buffer.from(`"${s}"`, "ascii"));
  return { skinned: has("Skin") || has("LimbNode") };
}

export function probeModel(file: string, ext: string): ModelProbe {
  try {
    if (ext === ".fbx") return fbxProbe(file);
    const json = gltfJson(file, ext);
    if (!json) return {};
    const count = (key: string): number => (Array.isArray(json[key]) ? (json[key] as unknown[]).length : 0);
    return { skinned: count("skins") > 0, animations: count("animations"), images: count("images") };
  } catch {
    return {};
  }
}

const str = (v: unknown): string | undefined => (typeof v === "string" && v.trim() !== "" ? v.trim() : undefined);
const bool = (v: unknown, fallback: boolean): boolean => (typeof v === "boolean" ? v : fallback);
const packageOf = (objectPath: string): string => objectPath.replace(/\.[^/]*$/, "");

/** The folder and asset name a call imports into, as the lock and source-control guards need them. */
export function importModelTarget(p: Json): { destination: string; name: string } | undefined {
  const file = str(p.filePath);
  const destination = str(p.destination)?.replace(/\/+$/, "");
  if (!file || !destination) return undefined;
  const name = sanitizeModelAssetName(str(p.name) ?? path.basename(file, path.extname(file)));
  return { destination, name };
}

async function call(ctx: ToolContext, method: string, params: Json, timeoutMs = READ_TIMEOUT_MS): Promise<Json> {
  const result = await ctx.bridge.call(method, params, ctx.callTimeoutMs ?? timeoutMs, { signal: ctx.signal });
  return result && typeof result === "object" ? (result as Json) : {};
}

const failed = (r: Json): string | undefined =>
  r.success === false ? (str(r.error) ?? str(r.message) ?? "the editor refused it without a reason") : undefined;

interface Row { path: string; name: string; className: string; playLength?: number | null }

async function listFolder(ctx: ToolContext, destination: string): Promise<Row[]> {
  try {
    const r = await call(ctx, "list_assets", { directory: destination, recursive: true, includeMetadata: true, limit: 2000 });
    if (failed(r)) return [];
    return ((r.assets as Json[] | undefined) ?? []).map((a) => ({
      path: String(a.path ?? ""),
      name: String(a.name ?? ""),
      className: String(a.className ?? ""),
      playLength: ((a.metadata as Json | undefined)?.playLength as number | null | undefined) ?? undefined,
    }));
  } catch {
    return [];
  }
}

/** Every content path string anywhere in a read result. */
function collectStrings(value: unknown, into: Set<string>, depth = 0): void {
  if (depth > 12 || value === null || value === undefined) return;
  if (typeof value === "string") {
    // A plain path, or one quoted after its class: Texture2D'/Game/T.T'.
    const p = value.match(/'(\/[^']+)'/)?.[1] ?? value;
    if (p.startsWith("/")) into.add(p);
    return;
  }
  if (Array.isArray(value)) {
    for (const v of value) collectStrings(v, into, depth + 1);
    return;
  }
  if (typeof value === "object") for (const v of Object.values(value as Json)) collectStrings(v, into, depth + 1);
}

const isTexture = (c: string): boolean => /^Texture/.test(c);
const isMaterial = (c: string): boolean => /^Material(Instance(Constant)?)?$/.test(c);

async function importAs(ctx: ToolContext, kind: Kind, file: string, destination: string, name: string, o: Options): Promise<Json> {
  if (kind === "skeletal") {
    return call(ctx, "import_skeletal_mesh", {
      filePath: file,
      packagePath: destination,
      name,
      importMaterials: o.importMaterials,
      importTextures: o.importTextures,
      importAnimations: o.importAnimations,
      createPhysicsAsset: o.createPhysicsAsset,
      replaceExisting: true,
      save: false,
    }, IMPORT_TIMEOUT_MS);
  }
  return call(ctx, "import_static_mesh", {
    filePath: file,
    packagePath: destination,
    name,
    importMaterials: o.importMaterials,
    importTextures: o.importTextures,
    // Nanite carries the render LODs; lightmap UVs only matter without it.
    generateLightmapUVs: !o.nanite,
  }, IMPORT_TIMEOUT_MS);
}

interface Options {
  importMaterials: boolean;
  importTextures: boolean;
  importAnimations: boolean;
  createPhysicsAsset: boolean;
  nanite: boolean;
}

async function describeMesh(ctx: ToolContext, meshPath: string, warnings: string[]): Promise<Json> {
  const mesh: Json = { path: meshPath };
  const info = await call(ctx, "get_mesh_info", { assetPath: meshPath }).catch((e: unknown) => ({ success: false, error: String(e) }) as Json);
  const why = failed(info);
  if (why) {
    warnings.push(`The mesh could not be read back (${why}).`);
    return mesh;
  }
  const slots = (info.materialSlots as Json[] | undefined) ?? [];
  mesh.bounds = { origin: info.boundsOrigin, boxExtent: info.boundsExtent };
  mesh.boxExtent = info.boundsExtent;
  mesh.materialSlots = slots;
  if (typeof info.vertexCount === "number") mesh.vertices = info.vertexCount;
  if (typeof info.lodCount === "number") mesh.numLODs = info.lodCount;
  const fallback = slots.filter((s) => s.isDefaultFallback === true);
  if (fallback.length > 0) {
    warnings.push(`${fallback.length} of ${slots.length} material slot(s) have no material and render with the engine default: ${fallback.map((s) => s.slotName).join(", ")}.`);
  }
  return mesh;
}

async function importModel(ctx: ToolContext, p: Json): Promise<Json> {
  const file = str(p.filePath);
  if (!file) throw new McpError(ErrorCode.INVALID_PARAMS, "import_model needs filePath: the .glb, .gltf or .fbx file to import.");
  const ext = path.extname(file).toLowerCase();
  if (!MODEL_EXTENSIONS.includes(ext)) {
    throw new McpError(ErrorCode.INVALID_PARAMS, `import_model takes ${MODEL_EXTENSIONS.join(", ")} files; ${path.basename(file)} is not one. Use asset(import_file) for other formats.`);
  }
  if (!fs.existsSync(file)) throw new McpError(ErrorCode.INVALID_PARAMS, `File not found: ${file}`);
  const target = importModelTarget(p);
  if (!target || !target.destination.startsWith("/")) {
    throw new McpError(ErrorCode.INVALID_PARAMS, "import_model needs destination: a content folder such as /Game/Generated/Models.");
  }
  const { destination, name } = target;
  const requested = (str(p.kind) ?? "auto") as "auto" | Kind;
  const onConflict = (str(p.onConflict) ?? "skip") as "skip" | "replace" | "error";
  const save = bool(p.save, true);
  const options: Options = {
    importMaterials: bool(p.importMaterials, true),
    importTextures: bool(p.importTextures, true),
    importAnimations: bool(p.importAnimations, true),
    createPhysicsAsset: bool(p.createPhysicsAsset, true),
    nanite: bool(p.nanite, true),
  };
  const warnings: string[] = [];
  const probe = probeModel(file, ext);

  // Which importer to use. An FBX the probe could not read is tried as
  // skeletal first and falls back to static if the skeletal import refuses it.
  let kind: Kind = requested === "auto" ? (probe.skinned === false ? "static" : "skeletal") : requested;
  const mayFallBack = requested === "auto" && probe.skinned === undefined;
  if (requested === "static" && probe.skinned === true) {
    warnings.push("The file carries a skin, and kind=static imports it without one, so it will not deform or animate.");
  }

  const before = await listFolder(ctx, destination);
  // Interchange may file the mesh in a subfolder (<name>/StaticMeshes/<name>),
  // so a mesh of this name anywhere under the destination is the conflict.
  const existing = before.find((r) => r.name === name
    && (r.path === `${destination}/${name}` || r.className === "StaticMesh" || r.className === "SkeletalMesh"));
  if (existing) {
    if (onConflict === "error") {
      throw new McpError(ErrorCode.INVALID_PARAMS, `${existing.path} already exists (${existing.className}). Pass onConflict=replace to reimport over it, or another name.`);
    }
    if (onConflict === "skip") {
      const existingKind: Kind | undefined = existing.className === "SkeletalMesh" ? "skeletal" : existing.className === "StaticMesh" ? "static" : undefined;
      const objectPath = `${existing.path}.${name}`;
      return {
        success: true,
        existed: true,
        skipped: true,
        kind: existingKind ?? existing.className,
        importedAssets: [],
        mesh: existingKind ? await describeMesh(ctx, objectPath, warnings) : { path: objectPath },
        animations: [],
        materials: [],
        textures: [],
        warnings: [...warnings, `${existing.path} already exists, so nothing was imported. Pass onConflict=replace to reimport over it.`],
      };
    }
  }

  let imported = await importAs(ctx, kind, file, destination, name, options);
  let refusal = failed(imported);
  if (refusal && mayFallBack && kind === "skeletal") {
    warnings.push(`The skeletal import refused the file (${refusal}), so it was imported as a static mesh.`);
    kind = "static";
    imported = await importAs(ctx, kind, file, destination, name, options);
    refusal = failed(imported);
  }
  if (refusal) {
    throw new McpError(ErrorCode.BRIDGE_ERROR, `import_${kind === "skeletal" ? "skeletal" : "static"}_mesh failed for ${file}: ${refusal}`);
  }

  // What the import produced: what it reported, plus anything new in the
  // folder, classified by the asset registry.
  const importedAssets = ((imported.importedAssets as unknown[] | undefined) ?? []).filter((x): x is string => typeof x === "string");
  const after = await listFolder(ctx, destination);
  const beforePaths = new Set(before.map((r) => r.path));
  const reported = new Set(importedAssets.map(packageOf));
  const produced = after.filter((r) => reported.has(r.path) || !beforePaths.has(r.path));
  const objectPathOf = (row: Row): string => `${row.path}.${row.name}`;
  const allImported = [...new Set([...importedAssets, ...produced.map(objectPathOf)])];

  const meshClass = kind === "skeletal" ? "SkeletalMesh" : "StaticMesh";
  const meshes = produced.filter((r) => r.className === meshClass);
  const meshRow = meshes.find((r) => r.name === name) ?? meshes[0];
  const otherKind = produced.find((r) => r.className === (kind === "skeletal" ? "StaticMesh" : "SkeletalMesh"));
  if (otherKind) warnings.push(`The import also produced a ${otherKind.className}: ${otherKind.path}.`);
  if (!meshRow) {
    const fromImport = importedAssets.find((x) => x.startsWith(`${destination}/${name}.`));
    if (!fromImport) {
      throw new McpError(ErrorCode.BRIDGE_ERROR, `The import reported success but no ${meshClass} was found in ${destination}. Produced: ${allImported.join(", ") || "nothing"}.`);
    }
  }
  const meshPath = meshRow ? objectPathOf(meshRow) : importedAssets.find((x) => x.startsWith(`${destination}/${name}.`))!;
  if (meshes.length > 1) warnings.push(`The file held ${meshes.length} meshes; mesh describes ${meshPath}.`);

  // Nanite before the save, so the saved asset carries it.
  let nanite: boolean | undefined;
  if (kind === "static") {
    if (options.nanite) {
      const r = await call(ctx, "set_nanite_settings", { assetPath: meshPath, enabled: true }, IMPORT_TIMEOUT_MS)
        .catch((e: unknown) => ({ success: false, error: String(e) }) as Json);
      const why = failed(r);
      if (why) warnings.push(`Nanite could not be enabled (${why}).`);
      nanite = !why;
    } else {
      nanite = false;
    }
  }

  let saved: boolean | undefined;
  if (save && allImported.length > 0) {
    const r = await call(ctx, "save_asset", { assetPaths: allImported }, IMPORT_TIMEOUT_MS)
      .catch((e: unknown) => ({ success: false, error: String(e) }) as Json);
    const why = failed(r);
    saved = !why;
    if (why) warnings.push(`Saving the imported assets failed (${why}); they are loaded but not written to disk.`);
  }

  const mesh = await describeMesh(ctx, meshPath, warnings);
  if (nanite !== undefined) mesh.nanite = nanite;

  const textures = produced.filter((r) => isTexture(r.className));
  const materialRows = produced.filter((r) => isMaterial(r.className));
  const texturePackages = new Set(textures.map((r) => r.path));

  // Which imported textures each material actually uses: the texture paths
  // its expressions or parameter values name, plus its saved package
  // dependencies, kept to the textures this import produced.
  const materials: Json[] = [];
  const deps = saved && materialRows.length > 0
    ? await call(ctx, "get_asset_dependencies", { packages: materialRows.map((r) => r.path) }).catch(() => ({}) as Json)
    : {};
  const byPackage = (deps.dependenciesByPackage as Record<string, string[]> | undefined) ?? {};
  for (const row of materialRows) {
    const objectPath = objectPathOf(row);
    const named = new Set<string>();
    const reads = [call(ctx, "read_material", { assetPath: objectPath })];
    if (row.className !== "Material") reads.push(call(ctx, "read_material_instance", { assetPath: objectPath }));
    for (const read of await Promise.all(reads.map((r) => r.catch(() => ({}) as Json)))) collectStrings(read, named);
    for (const d of byPackage[row.path] ?? []) named.add(d);
    const linked = [...new Set([...named].map(packageOf).filter((pkg) => texturePackages.has(pkg)))];
    materials.push({ path: objectPath, className: row.className, textures: linked });
  }
  const bare = materials.filter((m) => (m.textures as string[]).length === 0);
  if (textures.length > 0 && bare.length > 0) {
    warnings.push(`${bare.length} material(s) use none of the imported textures: ${bare.map((m) => m.path).join(", ")}.`);
  }

  if (options.importMaterials && materialRows.length === 0) {
    warnings.push("No materials were imported; the mesh renders with the engine's default material.");
  }
  if (options.importTextures && textures.length === 0) {
    warnings.push(probe.images === 0
      ? "The file carries no textures, so the materials are untextured."
      : `No textures were imported${probe.images ? ` although the file references ${probe.images} image(s)` : ""}; the materials are untextured.`);
  }

  const result: Json = {
    success: true,
    kind,
    importedAssets: allImported,
    mesh,
    materials,
    textures: textures.map(objectPathOf),
    animations: [] as Json[],
  };
  if (saved !== undefined) result.saved = saved;
  if (imported.updated === true || existing) result.replaced = Boolean(existing);

  if (kind === "skeletal") {
    const skeletonRow = produced.find((r) => r.className === "Skeleton");
    const skeletonPath = skeletonRow ? objectPathOf(skeletonRow) : str(imported.skeleton);
    if (skeletonPath) {
      const info = await call(ctx, "get_skeleton_info", { assetPath: skeletonPath }).catch(() => ({}) as Json);
      result.skeleton = { path: skeletonPath, boneCount: typeof info.boneCount === "number" ? info.boneCount : undefined };
    } else {
      warnings.push("No Skeleton was found for the imported skeletal mesh.");
    }
    const physicsRow = produced.find((r) => r.className === "PhysicsAsset");
    if (physicsRow) result.physicsAsset = objectPathOf(physicsRow);
    else if (options.createPhysicsAsset) warnings.push("No PhysicsAsset was created.");

    const readBack = new Map(((imported.animations as Json[] | undefined) ?? []).map((a) => [packageOf(String(a.path ?? "")), a]));
    const animations = produced.filter((r) => r.className === "AnimSequence").map((r) => {
      const fromImport = readBack.get(r.path);
      const playLength = typeof fromImport?.playLength === "number" ? fromImport.playLength : r.playLength ?? undefined;
      return { path: objectPathOf(r), playLength };
    });
    result.animations = animations;
    if (options.importAnimations && probe.animations && animations.length === 0) {
      warnings.push(`The file carries ${probe.animations} animation(s) and none were imported.`);
    }
  }

  if (bool(p.place, false)) {
    const placement: Json = { label: name };
    if (p.location !== undefined) placement.location = p.location;
    if (p.rotation !== undefined) placement.rotation = p.rotation;
    const placed = kind === "skeletal"
      ? await call(ctx, "spawn_skeletal_mesh_actor", { skeletalMesh: meshPath, ...placement })
      : await call(ctx, "place_actor", { actorClass: "StaticMeshActor", staticMesh: meshPath, ...placement });
    const why = failed(placed);
    if (why) {
      warnings.push(`The asset was imported but the actor could not be placed (${why}).`);
    } else {
      const label = str(placed.actorLabel) ?? name;
      let actorPath = str(placed.actorPath);
      if (!actorPath) {
        const details = await call(ctx, "get_actor_details", { actorLabel: label }).catch(() => ({}) as Json);
        actorPath = str(details.actorPath) ?? str(details.path);
      }
      result.actor = { label, path: actorPath };
      if (placed.existed === true) warnings.push(`An actor labelled ${label} was already in the level, so no new one was spawned.`);
    }
  }

  result.warnings = warnings;
  return result;
}

export const importModelAction: HandlerActionSpec = {
  kind: "handler",
  effect: "mutate",
  editorBound: "Composes the import_skeletal_mesh or import_static_mesh, set_nanite_settings, save_asset and placement bridge methods, and reads the result back over the bridge.",
  rawBridgeMethods: {
    import_skeletal_mesh: "mutate",
    import_static_mesh: "mutate",
    set_nanite_settings: "mutate",
    save_asset: "mutate",
    place_actor: "mutate",
    spawn_skeletal_mesh_actor: "mutate",
    list_assets: "read",
    get_mesh_info: "read",
    get_skeleton_info: "read",
    get_asset_dependencies: "read",
    get_actor_details: "read",
    read_material: "read",
    read_material_instance: "read",
  },
  paramSpec: IMPORT_MODEL_PARAMS,
  strictParams: true,
  timeoutMs: IMPORT_TIMEOUT_MS,
  writes: (p) => {
    const t = importModelTarget(p);
    return t ? [`${t.destination}/${t.name}`] : [];
  },
  description:
    "Import a model file (.glb, .gltf or .fbx) as a textured, ready-to-use asset in one call, whoever made the file. "
    + "kind=auto imports a skeletal mesh, with its Skeleton, PhysicsAsset and animations, when the file carries a skin or skeleton, and a static mesh with Nanite otherwise. "
    + "Materials and their base color, normal and metal/roughness textures come in as the engine's importer builds them. "
    + "place=true spawns a StaticMeshActor or SkeletalMeshActor at location and rotation. onConflict: skip (default) | replace | error. save defaults true. "
    + "Returns kind, importedAssets, mesh {path, bounds, boxExtent, materialSlots, vertices, numLODs, nanite}, skeleton {path, boneCount} and physicsAsset for a skeletal mesh, "
    + "animations [{path, playLength}], materials [{path, textures}], textures, actor {label, path} when placed, and warnings naming anything missing, "
    + "such as a material with no texture, so an untextured result never reads as a success.",
  handler: importModel,
};
