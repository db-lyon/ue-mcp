// @session per-session: Every category tool is cloned per session and dispatches against the addressed editor.
import { z } from "zod";
import type { ToolDef } from "../surface/tool-types.js";
import { categoryTool } from "../surface/category-tool.js";
import { SESSION_ID } from "../dispatch/lock-owner.js";
import { McpError, ErrorCode } from "../core/errors.js";
import type { EditorSession } from "../sessions/session.js";
import type { ActionSpec, BridgeActionSpec, ToolContext } from "../surface/tool-types.js";
import { actions as epicActions, schema as epicSchema } from "./epic/asset.generated.js";
import { specBp, schema as specSchema } from "./specs/asset.generated.js";
import { verifyEpicClothBinding } from "./cloth-bind-verify.js";

/** A generated bridge action with a followUp attached and a sentence added to its description. */
function withBridgeFollowUp(spec: ActionSpec, followUp: NonNullable<BridgeActionSpec["followUp"]>, note: string): ActionSpec {
  if (spec.kind !== "bridge") throw new Error(`withBridgeFollowUp: '${spec.description}' is not a bridge action`);
  return { ...spec, description: `${spec.description} ${note}`, followUp };
}

/** The generated array-of-objects schema with each element refusing undeclared keys. */
function strictItems(generated: z.ZodType | undefined): z.ZodType {
  const array = (generated as z.ZodOptional<z.ZodArray<z.ZodObject>>).unwrap();
  return z.array(array.element.strict()).optional().describe(generated?.description ?? "");
}
import { specBp as gameplaySpecBp, schema as gameplaySpecSchema } from "./specs/gameplay.generated.js";
import { borrowSchema } from "../surface/handler-spec.js";
import { assetGraphDiagramAction } from "./graph-diagrams.js";
import { diagramSchema } from "../diagram/action.js";
import { withInlineImage, inlineSchema } from "../dispatch/inline-image.js";
import { writesEntries } from "../dispatch/path-readers.js";
import { importModelAction } from "./asset-import-model.js";

/** bulk_upsert_data_assets writes the package each item's packagePath + name names, and nothing under dryRun. */
function upsertedDataAssets(p: Record<string, unknown>): string[] {
  if (p.dryRun === true || !Array.isArray(p.items)) return [];
  return (p.items as Array<Record<string, unknown> | null>).flatMap((item) =>
    typeof item?.packagePath === "string" && item.packagePath && typeof item.name === "string" && item.name
      ? [`${item.packagePath.replace(/\/+$/, "")}/${item.name}`]
      : []);
}

/**
 * Who a lock belongs to: the addressed editor, or this process when there is
 * no session behind the call (#817).
 *
 * The lock registry lives in the bridge, which is per editor, so the owner has
 * to match whatever `withAssetLocks` used on the dispatch path or an explicit
 * asset(unlock) would not match the lock asset(lock) took. Both read this.
 */
function lockOwner(ctx: ToolContext, params: Record<string, unknown>): string {
  const explicit = params.sessionId;
  if (typeof explicit === "string" && explicit.trim() !== "") return explicit;
  return ctx.session?.lockOwnerId ?? SESSION_ID;
}

/**
 * `asset(migrate)`, with a second editor as the destination (#817, plan 6.5).
 *
 * Migration is the one action with two editors in it: the call runs in the
 * editor holding the source assets and its output lands in another project
 * entirely. Naming that project as a path worked, but left two things to the
 * caller that the server already knows: which directory it is, and the fact
 * that the destination editor will not see the new packages until its asset
 * registry is rescanned. A destination editor answers both.
 *
 * The migrate call itself is unchanged and still goes to the source editor's
 * bridge; `toEditor` never reaches it.
 */
async function migrateAssets(
  ctx: ToolContext,
  p: Record<string, unknown>,
): Promise<unknown> {
  const requested = typeof p.toEditor === "string" ? p.toEditor.trim() : "";
  const explicitDir = typeof p.destinationContentDir === "string" ? p.destinationContentDir.trim() : "";

  let destination: EditorSession | undefined;
  let destinationContentDir = explicitDir;

  if (requested) {
    if (explicitDir) {
      throw new McpError(
        ErrorCode.INVALID_PARAMS,
        "Pass 'toEditor' or 'destinationContentDir', not both: they name the same thing and " +
          "there is no safe answer when they disagree.",
      );
    }
    if (!ctx.sessions) {
      throw new McpError(
        ErrorCode.INVALID_PARAMS,
        "'toEditor' addresses another editor this server drives, and there is no session registry here. " +
          "Pass 'destinationContentDir' with the target project's Content folder instead.",
      );
    }
    destination = ctx.sessions.resolve(requested);
    if (ctx.session && destination === ctx.session) {
      throw new McpError(
        ErrorCode.INVALID_PARAMS,
        `'${destination.name}' is the editor this call runs in, so there is nothing to migrate between. ` +
          "Address the source editor with 'editor' and the destination with 'toEditor'.",
      );
    }
    const dir = destination.project.contentDir;
    if (!dir) {
      throw new McpError(
        ErrorCode.INVALID_PARAMS,
        `Editor '${destination.name}' has no project bound, so it has no Content directory to migrate into.`,
      );
    }
    destinationContentDir = dir;
  }

  const result = (await ctx.bridge.call("migrate", {
    assetPaths: p.assetPaths,
    assetPath: p.assetPath,
    destinationContentDir,
    includeDependencies: p.includeDependencies,
    onConflict: p.onConflict,
    allowDirty: p.allowDirty,
    dryRun: p.dryRun,
  })) as Record<string, unknown>;

  if (!destination) return result;

  const out: Record<string, unknown> = {
    ...(result && typeof result === "object" ? result : { result }),
    destination: {
      editor: destination.name,
      project: destination.project.projectPath,
      contentDir: destinationContentDir,
    },
  };
  out.rescan = p.dryRun === true
    ? { attempted: false, reason: "dryRun copied nothing, so there is nothing to rescan." }
    : await rescanDestination(destination, contentPathsOf(p));
  return out;
}

/** The content directories a migrate landed in, derived from what it was asked to move. */
function contentPathsOf(p: Record<string, unknown>): string[] {
  const raw = [
    ...(Array.isArray(p.assetPaths) ? p.assetPaths : []),
    ...(typeof p.assetPath === "string" ? [p.assetPath] : []),
  ].filter((v): v is string => typeof v === "string" && v.startsWith("/"));

  const dirs = new Set<string>();
  for (const assetPath of raw) {
    const withoutObject = assetPath.split(".")[0];
    const slash = withoutObject.lastIndexOf("/");
    dirs.add(slash > 0 ? withoutObject.slice(0, slash) : withoutObject);
  }
  // Nothing recognisable to narrow by: rescan the whole game root rather than
  // leave the destination editor blind to what just landed in it.
  if (dirs.size === 0) return ["/Game"];
  return [...dirs].slice(0, 32);
}

/**
 * Make the migrated packages visible in the destination editor.
 *
 * Unreal does not notice files that appeared under Content while it was
 * running, so without this the assets are on disk and absent from every
 * registry query until someone restarts or rescans by hand. `diagnose_registry`
 * with `reconcile` is a forced synchronous scan of one path, which is exactly
 * the operation needed and already exists on the bridge.
 *
 * Best-effort by design: the migration itself has already succeeded, so a
 * destination editor that is closed or on an older plugin is reported, not
 * turned into a failure of a copy that worked.
 */
async function rescanDestination(
  destination: EditorSession,
  contentPaths: string[],
): Promise<Record<string, unknown>> {
  if (!destination.bridge.isConnected) {
    return {
      attempted: false,
      reason:
        `Editor '${destination.name}' is not connected, so its asset registry could not be rescanned. ` +
        "The files are on disk; that editor will see them when it next starts.",
    };
  }
  const scanned: string[] = [];
  const failed: Array<{ path: string; error: string }> = [];
  for (const contentPath of contentPaths) {
    try {
      await destination.guarded.call("diagnose_registry", {
        path: contentPath,
        recursive: true,
        reconcile: true,
      });
      scanned.push(contentPath);
    } catch (e) {
      failed.push({ path: contentPath, error: e instanceof Error ? e.message : String(e) });
    }
  }
  return failed.length === 0
    ? { attempted: true, editor: destination.name, scanned }
    : { attempted: true, editor: destination.name, scanned, failed };
}

export const assetTool: ToolDef = categoryTool(
  "asset",
  "Asset management: list, search, read, CRUD, import meshes/textures, datatables, stringtables.",
  {
    list: specBp("read", "List assets through the Asset Registry, including mounted plugin roots. Filter by classPaths (including subclasses), classFilter, nameRegex and skeletonPath. includeMetadata adds animation skeleton and playLength in seconds from registry tags without loading assets. Cursor-paginated with totalMatched, hasMore and nextCursor; maxResults is a deprecated spelling of limit.", "list_assets"),
    search: {
      kind: "handler",
      effect: "read",
      editorBound: "Wraps the search_assets bridge method, resolving content roots first.",
      rawBridgeMethods: { search_assets: "read" },
      params: { required: ["query"], optional: ["directory", "classFilter", "maxResults", "searchAll", "cursor", "limit"] },
      description: "Search by name/class/path. maxResults is a deprecated spelling of limit and sizes the page when limit is omitted. With extra content roots configured and no directory, this searches each root and pages ONE ROOT AT A TIME, so a cursor has to be passed back together with the directory it came from. classFilter (alias typeFilter) keeps only assets whose class name contains it, case-insensitive, as list_assets does.",
      handler: async (ctx, p) => {
        const { action: _, maxResults, ...rest } = p;
        // One page size, whichever spelling the caller used. The bridge reads
        // `limit` only, so `maxResults` is resolved here rather than in C++.
        const limit = (p.limit as number | undefined) ?? (maxResults as number | undefined);
        const call = { ...rest, ...(limit !== undefined ? { limit } : {}) };
        const roots = ctx.project.config.contentRoots;
        // If no directory specified and contentRoots configured, search each root and merge
        if (!p.directory && roots && roots.length > 0) {
          if (typeof p.cursor === "string" && p.cursor !== "") {
            throw new McpError(
              ErrorCode.INVALID_PARAMS,
              `A cursor names one content root, and this call searches ${roots.length} of them (${roots.join(", ")}). `
              + "Pass 'directory' set to the root the cursor came from, alongside the cursor, to continue that root. "
              + "Each root's own nextCursor is reported per root on the first page.",
            );
          }
          const cap = limit ?? 50;
          const allResults: Array<Record<string, unknown>> = [];
          const perRoot: Array<Record<string, unknown>> = [];
          for (const root of roots) {
            const res = await ctx.bridge.call("search_assets", { ...call, directory: root }) as Record<string, unknown>;
            if (res.results && Array.isArray(res.results)) {
              allResults.push(...(res.results as Array<Record<string, unknown>>));
            }
            // Per root, because one cursor cannot address several of them. A
            // root left unsearched because the cap was already reached says so,
            // rather than reading as a root with nothing in it.
            perRoot.push({
              directory: root,
              count: res.count ?? 0,
              total: res.total,
              hasMore: res.hasMore === true,
              nextCursor: res.nextCursor,
            });
            if (allResults.length >= cap) break;
          }
          const searched = perRoot.length;
          return {
            query: p.query ?? "",
            searchScope: roots,
            roots: perRoot,
            rootsSearched: searched,
            rootsUnsearched: roots.length - searched,
            resultCount: Math.min(allResults.length, cap),
            results: allResults.slice(0, cap),
            hasMore: allResults.length > cap || perRoot.some((r) => r.hasMore === true) || searched < roots.length,
            success: true,
          };
        }
        return ctx.bridge.call("search_assets", call);
      },
    },
    read:           specBp("read", "Read asset via reflection.", "read_asset"),
    read_properties: specBp("read", "Read asset properties with values. Blueprint paths resolve to the generated-class CDO (#568). propertyName accepts dotted/indexed paths into nested structs, array elements, and instanced subobjects (e.g. `Config.Traits[1].Params.Field`), and keyed paths that pick the one array element whose field equals a value (`Profiles[ProfileId=Axe].Offset.Scale3D`, reported back as indexedPath and resolvedPropertyName); landing on an array of subobjects also lists each element's index+class (#527). expandDepth inlines the properties of subobjects OWNED by this asset, so a data asset's nested payload comes back in ONE call instead of a reference you have to chase (#755); references to OTHER assets are marked expandable rather than followed, unless expandExternal=true. Capped by maxExpandedObjects with expansionTruncated reported. Find an array element by field value in a data asset without reading the whole array, e.g. `Profiles[Id=Primary].Presentation.Mesh` reads exactly one matching element. A nested key such as `[Meta.Id=Foo]` also works; no match or several matches are refused with the count and sample values.", "read_asset_properties"),
    list_properties: specBp("read", "List reflected properties on any asset.", "read_asset_properties"),
    get_properties: specBp("read", "Read property values on any asset; the same read as read_properties with includeValues on by default. propertyName accepts dotted/indexed/keyed paths into nested structs, array elements, and instanced subobjects, so one leaf of one element reads without dumping the array: `Profiles[ProfileId=Axe].Offset.Scale3D`. valueFormat='json' returns structured values. resolvedPropertyName reports the numeric path matched; indexedPath is also returned for keyed paths.", "get_asset_properties"),
    duplicate:      specBp("mutate", "Duplicate any asset, including an Enhanced Input InputAction with independent copies of its instanced triggers, modifiers and PlayerMappableKeySettings. sourcePath and destinationPath name the assets; onConflict=error refuses an existing destination. Verify with gameplay(read_input_action). Rollback deletes the copy.", "duplicate_asset"),
    rename:         specBp("mutate", "Rename asset: pass assetPath and newName, or sourcePath and destinationPath. World Partition levels are detected and their __ExternalActors__/__ExternalObjects__ packages migrate atomically alongside the .umap, source-side redirectors get fixed up, and the active editor world is swapped to blank if it matches the source (#409). Refuses if any package is dirty - save first. If a prior rename left externals orphaned at the old path, re-running reconciles them. Rollback descriptor is emitted even on partial failure so the inverse rename can recover. `force=true` lets the call merge into a destination with pre-existing externals (used by rollback). For batches of 3+ scene-referenced non-world assets use bulk_rename instead.", "rename_asset"),
    bulk_rename:    { ...specBp("mutate", "Batched rename using IAssetTools::RenameAssets. Each renames[] item is exactly one of {sourcePath, destinationPath (full package path with the asset name)}, {assetPath, newName} or {sourcePath, newPackagePath, newName}; an unknown or mixed key, or a destinationPath naming an existing folder, refuses the whole batch with invalidItems before anything moves (#1291). It runs as a single transaction with one redirector-fixup pass (matches Content Browser drag). Use this over looped rename for scene-referenced assets. World assets are rejected (status=rejected_world); use rename_asset which handles WP externals atomically (#409). The fix-up pass cannot see a referencer that is not loaded, so each renamed item reports redirectorLeft and the result carries redirectorsLeft/redirectorsRemoved plus redirectorPackages, which feeds straight into fixup_redirectors (#908). A batch that would leave another object of a multi-object package at the old path is refused with reason=package_objects_left_behind and splitPackages naming each one; nothing moves (#1137).", "bulk_rename_assets"), writes: writesEntries("renames", "sourcePath", "assetPath") },
    fixup_redirectors: specBp("mutate", "Clean up ObjectRedirectors left at the old paths after a move, bounded to exactly the packages you name. Preflights each redirector, its destination, and its hard AND soft referencers, then reports packagesToLoad/packagesToSave before touching anything; dryRun=true stops there. The real run loads only those referencers (a soft reference in an unloaded package is what the rename's own fix-up pass misses), rewrites them, saves them, RE-QUERIES the asset registry, and deletes a redirector only when nothing references it any more, reporting kept vs deleted per package with the referencers that survived. Naming a whole content root is refused unless allowProjectWide=true, so this can never turn into a project-wide resave. Protected mounts are refused outright. Runs unattended: it never calls the editor's interactive fix-up, so no 'No referencing assets found' message or Redirector Update Report modal can block it, and the result summarises fixed (redirectors whose referencers were all repointed), deleted, and noReferencers (#1266). dryRun is the way to preview; save=false repoints the referencers in memory without writing them and keeps every redirector they reference (#908). deleteRedirectors=false saves the repointed referencers and keeps the redirector stubs, reported as kept (#1828).", "fixup_redirectors"),
    move:           specBp("mutate", "Move asset: pass sourcePath and destinationPath. The same call as rename.", "move_asset"),
    delete:         specBp("mutate", "Delete asset. force defaults to false and is a REAL guard: the bridge asks the Asset Registry for referencers first and refuses with success=false, reason='has_referencers' and the full referencers list rather than destroying an asset other packages point at (#976). force=true takes the force-delete path, which also auto-closes open asset editors (#278). On a delete the editor attempted and could not finish, the reason is open_in_editor / has_referencers / in_memory_referenced / package_read_only / package_dirty / unknown, with referencers, inMemoryReferencers, packageReadOnly and packageDirty diagnostics (#601). A World Partition map takes its __ExternalActors__ and __ExternalObjects__ packages with it (marked for delete under revision control), reported as externalPackagesDeleted; any left on disk are listed in externalPackagesRemaining with success=false, and deleting the same path again finishes them (#1851). The open map is refused with reason=map_open (open another map first), as is any delete during play.", "delete_asset"),
    delete_batch:   specBp("mutate", "Batch-delete assets. Per-path status is deleted | absent | protected | refused | failed, plus reason+referencers on refused and failed entries. A referenced asset is refused per entry with force=false and the rest of the batch still runs, so one guarded asset never hides behind a bare failed count (#976, #278). Result carries deleted/absent/refused/failed/protected/total.", "delete_asset_batch"),
    create_data_asset: specBp("mutate", "Create UDataAsset instance of custom class. className accepts the C++ spelling with or without the A/U/F/E prefix (UMyConfig and MyConfig both resolve), a /Script/Module.ClassName path, or a loaded class name; a failed lookup lists the spellings tried and the closest matches (#823).", "create_data_asset"),
    create_asset_by_class: specBp("mutate", "Create an asset of ANY concrete UObject class (not just UDataAsset) - physical-material subclasses, curves, settings objects. className accepts the C++ spelling with or without the A/U/F/E prefix, a /Script/Module.ClassName path, or a loaded class name (#823). Actors/components and specialized assets (Blueprint/Material) have dedicated actions (#726).", "create_asset_by_class"),
    read_graph: specBp("read", "Read the NODE GRAPH of any EdGraph-backed asset: every graph in it, every node, and every node's pins with what each pin is connected to. Reflection cannot reach topology: UEdGraphNode declares its Pins array with no UPROPERTY, and UEdGraphPin is a plain class rather than a UObject, so no set_property, reflect_instance or find_object can read, break or make a connection (#1059). For the EdGraph types with no category of their own, CustomizableObject (Mutable) among them. A Blueprint, a PCG graph or a Material is REFUSED here and pointed at blueprint(read_graph) / blueprint(get_connections) / pcg(read_graph) / material(read_graph), which own those types and address them in their own terms. Each node reports name, path, class, title, position and comment; each pin reports name, pinId, direction, type, defaultValue and linkedTo[] naming the node and pin at the other end. Node settings themselves are read with reflection(action='reflect_instance') on the node path this returns, which already works; this reports what that cannot see. connectionCount is per graph and counts each wire once; nodesReported is how many nodes this call emitted, which maxNodes can cut below a graph's own nodeCount. A node reported with hasNoPins is broken: AllocateDefaultPins never ran for it, so it can never be wired and the editor cannot draw it. Each node also reports nodeGuid. To change the graph use connect_graph_pins, disconnect_graph_pins, add_graph_node and remove_graph_node, which go through the graph's own schema. An asset with no graph answers with an empty list and says so rather than failing.", "read_asset_graph"),
    connect_graph_pins: specBp("mutate", "Connect two pins in any EdGraph-backed asset with no category of its own, CustomizableObject (Mutable) among them, through the graph's own schema (TryCreateConnection), so the graph type's rules decide what is legal. A refusal returns the schema's own message with reason='schema_disallowed'. Address each end by node (nodeGuid, node path, name or unique title from read_graph) and pinId, which is the reliable form because pin names repeat on some node types; pin name plus direction also works. A pinId alone needs no node. brokenLinks lists any link the schema replaced. Rollback: disconnect_graph_pins. A Blueprint, Material or PCG graph is refused and pointed at its own category.", "connect_graph_pins"),
    disconnect_graph_pins: specBp("mutate", "Break links in an EdGraph-backed asset through its schema. With a target pin, breaks that one link (BreakSinglePinLink); without one, breaks every link on the source pin (BreakPinLinks). Pins are addressed as in connect_graph_pins. A link that does not exist is reported with wasConnected=false and nothing changes. Rollback: connect_graph_pins when exactly one link was broken; otherwise brokenLinks names each one.", "disconnect_graph_pins"),
    add_graph_node: specBp("mutate", "Add a node to an EdGraph-backed asset's graph through the schema's own node action, so its pins are allocated and it is parented to the graph. nodeClass is the class the action spawns (a CustomizableObjectNode class for Mutable, a SoundNode class for a SoundCue); actionName picks a menu entry by name ('category|name' also works) when several actions spawn the same class. When nothing matches, the error lists availableActions. spawnMode=direct constructs nodeClass itself (CreateNewGuid, PostPlacedNewNode, AllocateDefaultPins), and auto does that only for a schema that publishes no node actions. Returns nodeGuid, nodePath and every pin with its pinId. Rollback: remove_graph_node.", "add_graph_node"),
    remove_graph_node: specBp("mutate", "Remove a node from an EdGraph-backed asset's graph: the schema breaks its links, then the node is destroyed. A node the graph type forbids deleting (a root or output node) is refused. brokenLinks names every link it had so they can be re-made. Rollback: add_graph_node with the same class and position when exactly one schema action spawns it (lossy: a fresh default node); otherwise rollbackPossible=false.", "remove_graph_node"),
    create_customizable_object: specBp("mutate", "Create a Mutable CustomizableObject through Mutable's own factory, so it holds its Source graph with the Base Object node and can be authored with add_graph_node and connect_graph_pins at once. An asset made with create_asset_by_class has no graph. Returns objectPath, graphName, rootNode (nodeGuid and pins with pinIds) and every graph node. onConflict=skip returns an existing CustomizableObject as existed; error refuses. Fails with 'Mutable plugin not available' when the plugin is off. Rollback: delete_asset.", "create_customizable_object"),
    compile_customizable_object: specBp("mutate", "Compile a Mutable CustomizableObject synchronously, without saving or gathering references, and report the outcome: state, compiled, and the LogMutable errors and warnings the compile wrote. A failed compile returns success=false with the first error. Fails with 'Mutable plugin not available' when the Mutable plugin is not enabled.", "compile_customizable_object"),
    create_subobject: specBp("mutate", "Create a named subobject OWNED by an existing asset, inside that asset's package, and return its object path for later property writes. This is the missing half of editing a data asset whose payload is named subobjects referenced from a struct array: set_property, bulk_set_properties and append_array_elements can edit the entries, and this makes a new one. Component classes are accepted, unlike create_asset_by_class; Actors are refused because they are spawned into a level. className takes a /Script/Module.Class path, which is how you name a plugin class the Python `unreal` module never exposes. The new object is created RF_Standalone and the package is saved in the same call, so it survives the garbage collection that used to eat a fresh object within one call and is reachable by path from the next one. properties are applied to a throwaway instance first, so a bad path or value creates nothing. outer='asset' (default) gives '<asset>.<name>'; outer='package' puts it beside the asset in the package (#975).", "create_subobject"),
    bulk_upsert_data_assets: { ...specBp("mutate", "Create or update up to 500 UDataAsset instances in ONE call. Every descriptor is first applied to a transient copy, so a bad class, property path, or value rejects the whole batch before a package is touched; nothing is half-written by a typo. Per-item status is created | updated | unchanged | skipped | failed (dryRun reports wouldCreate | wouldUpdate | wouldRemainUnchanged | wouldSkip), each with its own error when it failed. Replaying the same request returns unchanged, and only changed packages are saved. Emits a rollback descriptor that restores prior values and deletes what it created.", "bulk_upsert_data_assets"), writes: upsertedDataAssets },
    save:           specBp("mutate", "Save one asset, exactly the packages named by assetPaths, or every dirty asset under /Game when both are omitted. assetPaths resolves each asset, object or package path to its loaded package (naming a World Partition actor names its external package), refuses the whole call before writing anything if one names nothing in memory, and reports each package as saved, notDirty or failed with a reason; no other package is written. The save-everything form refuses a call carrying any key it does not take, so a misspelt selector cannot widen it. force=true saves regardless of the dirty flag - several edits (OFPA level actors, some subsystem property writes) never mark their package dirty, so a dirty-only save skipped them and still reported success. Returns the package name plus on-disk file path, size and mtime so the write can be verified rather than trusted (#768). A failed save returns the engine's reason in error and saveDiagnostics, and when the engine refused a reference to a private object, illegalReference names that object, the object and property holding it, and how to clear it (#1120).", "save_asset"),
    save_all_dirty: specBp("mutate", "Flush every dirty package to disk in one call. Reports the packages it attempted, which ones reached disk (with file path, size and mtime) and which are still dirty afterwards, because a bare savedAll boolean has come back true while packages were never written (#768).", "save_all_dirty"),
    read_mesh_materials: specBp("read", "Read every mesh material slot, effective shading properties through instance overrides, parent chain, LOD section-to-slot mappings and Nanite state. Read-only.", "read_mesh_materials"),
    set_mesh_material:    specBp("mutate", "Assign material to static mesh slot.", "set_mesh_material"),
    set_mesh_materials_batch: { ...specBp("mutate", "Assign materials across many meshes and slots in one call, so an N mesh x M slot kit costs one round trip instead of N*M. StaticMesh and SkeletalMesh both work. Address a slot by slotName (survives a reimport reordering slot indices) or by slotIndex (default 0); passing both is rejected when they disagree. Every submitted assignment returns its own index/ok/status/error, status being ok|updated|unchanged|invalid|protected|duplicate|not_found|slot_not_found|failed|skipped. Default is all-or-nothing: any preflight rejection aborts before a mesh is touched. Pass continueOnError to apply the assignments that did pass and keep the rejects reported alongside them. Each mesh is written and saved once no matter how many of its slots the batch names, and the rollback payload restores only the writes that landed (#822).", "set_mesh_materials_batch"), writes: writesEntries("assignments", "assetPath") },
    recenter_pivot:       specBp("mutate", "Move static mesh pivot to geometry center. With assetPaths, the first mesh sets the reference pivot for all of them.", "recenter_pivot"),
    import_static_mesh:   specBp("mutate", "Import from FBX, OBJ, or GLB/glTF (glTF routes through Interchange) (#549). importUniformScale=100 fixes metre-authored FBX (#687).", "import_static_mesh"),
    import_model:         importModelAction,
    import_skeletal_mesh: specBp("mutate", "Import skeletal meshes with scale, replacement, target skeleton or a new skeleton, and optional material/texture import. importAnimations=true also brings in the animations the file carries, glTF included, read back under animations. importer=interchange supplies an explicit pipeline stack so UE 5.8 applies the settings; auto selects it on 5.8 and later. Legacy uses FbxImportUI. dryRun validates first; save defaults false. Returns importedAssets, meshes with bounds, material slots, skeleton and sockets, plus boxExtent, morphTargets and numLODs. Import changes may require backup restoration.", "import_skeletal_mesh"),
    import_animation:     specBp("mutate", "Import anim from FBX. importSettings sets any FbxAnimSequenceImportData or FbxImportUI field by UPROPERTY name or dotted path, e.g. {bSnapToClosestFrameBoundary: true} for clips whose length is not frame-aligned; a bool may drop its b prefix. An unknown key fails before anything is imported (#1134). filePaths imports a batch of FBX files into one folder with the same settings, one row per file under files. animations reads back each imported AnimSequence: path, playLength, numberOfFrames, numberOfKeys, frameRate, boneTrackCount, curveCount, enableRootMotion, and hasRootMotion with rootTravel from the root bone track (#1228).", "import_animation"),
    import_file:          specBp("mutate", "Import any source file through a chosen factory, unattended. factoryClass names a UFactory subclass by name or /Script path, including one a plugin ships (resolved at runtime; omit it to let the editor pick by extension). factoryProperties sets that factory's properties by UPROPERTY name or dotted path before the import runs, which is how a factory that raises its own options dialog is told to use the supplied options instead, since unattended mode cancels the dialog and the import with it. The file extension is checked against the factory's formats first. An unknown property fails before anything is imported (#1096). Imported assets are saved by default and imported[] reports saved, saveError or dirtyNotSaved per asset; save=false leaves them dirty (#1280). A .csv imports into a DataTable with rowStruct (or the row struct of a DataTable already at the destination) and the dialog's ignoreExtraFields, ignoreMissingFields and importKeyField, never raising the DataTable Options dialog; an unattended .csv import with no row type is refused, and the importer's problems are returned as problems.", "import_file"),
    import_font:          specBp("mutate", "Import a .ttf/.otf (or .ttc/.otc collection) as a FontFace asset, with no import dialog. hinting and loadingPolicy set the face's own options; createFont=true also makes <name>_Font, a runtime Font whose Default typeface is this face. Returns path and the subFaces the file holds. onConflict: skip (default) | error | replace (reimport the bytes) (#1377).", "import_font"),
    create_font:          specBp("mutate", "Create a runtime Font (composite font) whose default typeface has one entry per FontFace: fontFaces[] are FontFace asset paths and typefaceNames[] their entry names in the same order (Regular, Bold, Italic). This is the FTypefaceEntry/FFontData write Python cannot make. onConflict=update rewrites an existing font's default typeface and reports previousTypefaces (#1377).", "create_font"),
    import_texture:       specBp("mutate", "Import image. sRGB/compressionSettings/lodGroup/neverStream are applied at import time (folded in, no second call needed) (#661).", "import_texture"),
    create_render_target_2d: specBp("mutate", "Create and persist a TextureRenderTarget2D asset. Render format is applied before resource initialization.", "create_render_target_2d"),
    generate_skeletal_mesh_lods: specBp("mutate", "Generate auto-reduced LODs on one SkeletalMesh, a list, or every SkeletalMesh in a folder, through the engine's RegenerateLOD (#1372). lodCount counts LOD 0; trianglePercentages gives each later LOD its triangle percentage of LOD 0, otherwise the engine's reduction settings apply. Idempotent: a mesh already at lodCount is skipped unless skipExisting=false, and a mesh with more LODs is never trimmed. Imported LODs are kept unless regenerateImported=true. dryRun reports without changing anything. Each mesh row lists every LOD with triangles, vertices, generated and trianglePercentage.", "generate_skeletal_mesh_lods"),
    read_skeletal_mesh_build_settings: specBp("read", "Read a SkeletalMesh's per-LOD FSkeletalMeshBuildSettings without changing anything. lodIndex and allLods are mutually exclusive. Returns assetPath, lodCount and lods[] of {lodIndex, beforeBuildSettings, afterBuildSettings (identical on a read), beforeOptimizeForInstancing, afterOptimizeForInstancing, changed}, where each settings object carries bRecomputeNormals, bRecomputeTangents, bUseMikkTSpace, bComputeWeightedNormals, bRemoveDegenerates, bUseHighPrecisionTangentBasis, bUseHighPrecisionSkinWeights, bUseFullPrecisionUVs, bUseBackwardsCompatibleF16TruncUVs, bOptimizeForInstancing, thresholdPosition, thresholdTangentNormal, thresholdUV, morphThresholdPosition and boneInfluenceLimit.", "read_skeletal_mesh_build_settings"),
    set_skeletal_mesh_optimize_for_instancing: specBp("mutate", "Write bOptimizeForInstancing on a SkeletalMesh's LOD build settings, which reorders the skin data so instanced draws of the mesh batch. Only LODs whose current value differs are touched, and the asset is only rebuilt and saved when at least one changes, so a call that asks for the value already set is a no-op. Read the current state with read_skeletal_mesh_build_settings first. lodIndex and allLods are mutually exclusive. Returns assetPath, lodCount and lods[] of {lodIndex, beforeBuildSettings, afterBuildSettings, beforeOptimizeForInstancing, afterOptimizeForInstancing, changed}.", "set_skeletal_mesh_optimize_for_instancing"),
    get_static_mesh_build_settings: specBp("read", "Read a StaticMesh source model's FMeshBuildSettings (bRecomputeNormals, bRecomputeTangents, bUseMikkTSpace, bRemoveDegenerates, bGenerateLightmapUVs, BuildScale3D and every other field) by its engine property name. lodIndex picks the source model (default 0). Returns settings and sourceModelCount.", "get_static_mesh_build_settings"),
    set_static_mesh_build_settings: specBp("mutate", "Write FMeshBuildSettings fields on a StaticMesh source model, then rebuild and save it. settings is keyed by engine property name, e.g. {bRecomputeNormals: true}; an unknown name or wrong type refuses the whole call before anything changes. A call that changes nothing skips the rebuild. Returns previous and settings, and rolls back to the previous values. BuildScale3D scales only the render vertices: the editor keeps taking bounds from the unscaled source geometry, so a non-unit BuildScale3D also returns bounds, renderBounds, boundsMatchRender and a warning. To resize a mesh use scale_mesh_geometry.", "set_static_mesh_build_settings"),
    scale_mesh_geometry: specBp("mutate", "Bake a scale into a StaticMesh's geometry: every source LOD and the hi-res source are transformed (normals and tangents corrected), then render data and bounds are rebuilt, so get_mesh_bounds, actor bounds and the rendered size all follow. factor is a number or {x, y, z}, every component above 0; pivot is the mesh-space point that stays fixed (default origin). Sockets and simple collision move with the geometry unless scaleSockets or scaleCollision is false; a rotated box, sphere or capsule under a non-uniform scale is fitted and counted in collision.approximated. outputPath scales a copy and leaves assetPath untouched. Returns previousBounds, bounds, lods[], socketsScaled and collision. In place, rolls back with the inverse scale; with outputPath, by deleting the copy.", "scale_mesh_geometry"),
    read_skeletal_mesh_skin_weights: specBp("read", "Read existing per-vertex skin influences from one SkeletalMesh source LOD and profile. The caller must name 1-256 source MeshDescription vertex IDs, so a read cannot dump a whole mesh. Each influence returns boneName, boneIndex, normalized weight and exact uint16 rawWeight. Render data may use 8-bit weights unless high-precision skin weights are enabled. Generated LODs without source geometry are refused.", "read_skeletal_mesh_skin_weights"),
    read_skeletal_mesh_bone_vertex_bounds: specBp("read", "Measure where each bone's skinned vertices sit on one SkeletalMesh source LOD and profile, so physics bodies, sockets and hit volumes can be sized from the mesh instead of guessed. By default each source vertex counts once, for its dominant bone; minWeight counts it for every bone weighing at least that much. boneNames limits the report to those bones (a named bone with no vertices comes back with vertexCount 0); omitted, every bone that owns a vertex is listed. Each bone returns boneName, boneIndex, parentName, vertexCount, bindPose (its component-space reference transform), componentSpace {min, max, center, extent} in the bind pose and boneSpace {min, max, center, extent} in the bone's own bind-pose frame, the frame a physics body on that bone uses. Also returns vertexCount, unweightedVertexCount and, with minWeight, belowThresholdVertexCount. Read-only.", "read_skeletal_mesh_bone_vertex_bounds"),
    read_skeletal_mesh_vertices: specBp("read", "Read source vertices of one SkeletalMesh source LOD and profile in bulk, to analyse a part before moving or reweighting it. Select with boneNames (vertices weighted to any of those bones, includeChildBones adds the bones below them, minWeight sets the least summed weight on them), box {min, max} in the component-space bind pose, both, or neither for every vertex. include picks positions, weights and triangles (default positions and weights). Each vertex returns vertexIndex (the source ID read_skeletal_mesh_skin_weights and set_skeletal_mesh_skin_weights take), position, influences [{boneName, boneIndex, weight}] and, with boneNames, selectedWeight. triangles lists each triangle whose three corners are selected, with triangleIndex, vertexIndices and polygonGroup, once across pages. Pages with offset and limit (default 2000, at most 20000) and returns hasMore and nextOffset; dumpToFile writes the whole selection to outputPath (default under Saved/UE_MCP/SkeletalMeshVertices) and returns only the summary. Always returns vertexCount, selectedVertexCount and selectedBounds. Read-only.", "read_skeletal_mesh_vertices"),
    set_skeletal_mesh_skin_weights: specBp("mutate", "Replace skin influences on explicitly selected source MeshDescription vertices in one existing SkeletalMesh LOD/profile. The complete batch is validated before mutation: invalid or duplicate vertices/bones, non-finite/negative/out-of-range weights and all-zero sets fail without a write. Unreal's FBoneWeights normalizes, quantizes to uint16 source weights and prunes ordinary edits to its influence limit; actual before/after values are read back. Other source vertices and source profiles are untouched. Rebuilding may refresh derived render data and dependent generated LODs. A changed mesh is rebuilt and saved; an identical request is a no-op. Rollback payloads use restoreRawWeights with exact uint16 rawWeight values.", "set_skeletal_mesh_skin_weights"),
    transform_skinned_part: specBp("mutate", "Move one rigid part of a SkeletalMesh with its bone: the bone's reference pose and every source vertex skinned to it or to a bone below it, in every LOD, by translation and/or rotation about the bone's origin. space picks the axes: bone (its bind-pose frame, default) or component. A vertex moves by its weight on those bones. Every LOD is read and checked before anything is written, so the edit is all-or-nothing: a LOD without source geometry that is not generated, bones that differ from the reference skeleton, or no LOD 0 vertex on the part refuse the call. A LOD with no vertex on the part is reported with verticesMoved 0, not refused. Vertices move in place in each LOD's source geometry, so hard edges and imported normals are kept (turned with the part on a rotation) whatever the LOD's recompute settings; generated LODs follow their base LOD. Returns per LOD verticesMoved, fullyWeighted, partiallyWeighted, and after the rebuild renderVerticesMoved, maxRenderPositionErrorCm and maxRenderNormalChangeDegrees against where the move should put each drawn vertex. dryRun reports the same plan without writing. Rolls back with the inverse move when every moved vertex moved rigidly.", "transform_skinned_part"),
    read_cloth_data:     specBp("read", "Read Chaos cloth data on a skeletal mesh: per clothing asset, its configs (reflected properties), LOD count, and per-LOD point-weight-map summary (name, target, vertex count, min/max - including the MaxDistances mask). Also reports which render sections each clothing asset is bound to (boundSections, bound), every section of every LOD (sections: lodIndex, sectionIndex, materialIndex, usesCloth, clothingAsset, assetLodIndex) and unboundClothingAssets: an asset bound to no section never simulates. Each clothing asset also reports lodMap, the clothing LOD per mesh LOD, where -1 means unbound (#595/#1139/#2169).", "read_cloth_data"),
    bind_cloth_to_section: specBp("mutate", "Bind a clothing asset to one render section so it simulates, as the skeletal mesh editor's section clothing dropdown does. Whatever the section was bound to is unbound first, and a stale LodMap entry (the mesh LOD still mapped to a clothing LOD with no section bound) is cleared before the bind. The section is read back: a bind that did not take fails with cloth_bind_not_applied and a verification object naming the section's state and the asset's LodMap. lodIndex and sectionIndex are validated against the mesh, assetLodIndex against the clothing asset. Saves the mesh; rolls back to the previous binding (#1139, #2169).", "bind_cloth_to_section"),
    read_skeletal_mesh_weight_report: specBp("read", "Report how a SkeletalMesh's skin weight is shared between bones over a render section (sectionIndex), any number of source vertices (vertexIds), or the whole LOD. Each bone returns summedWeight, meanWeight, share of the selection's total weight and the vertexCount it touches. boneGroups totals named bone sets, so 'what share of the poncho rides on the arms' is one call; includeChildBones adds every bone below each named one. For a section, render repeats the group shares over the built render vertices, which shows what a rebuild produced. Read-only.", "read_skeletal_mesh_weight_report"),
    restrict_skeletal_mesh_influences: specBp("mutate", "Limit the skin influences of a render section (sectionIndex) or any number of source vertices (vertexIds) to allowedBones, with includeChildBones to allow the bones below them. Weight on other bones moves to the nearest allowed ancestor (removedWeight=nearestAncestor, the default; a bone with no allowed ancestor gives its weight to the allowed bone nearest the vertex) or is spread over the vertex's remaining allowed weights (proportional). Every vertex is renormalized to sum to 1 within the LOD's influence limit. Every vertex is read and checked before anything is written; the edit is made to the source geometry and rebuilt, so later rebuilds keep it. Returns changedVertices, the before and after weight report (with boneGroups totals), the render shares after the rebuild for a section, and disallowedInfluencesAfter, read back from storage. dryRun reports without writing. Saves by default. The previous weights go to a snapshot file, and the rollback is restore_skeletal_mesh_snapshot with it.", "restrict_skeletal_mesh_influences"),
    restore_skeletal_mesh_snapshot: specBp("mutate", "Put back the source vertex positions and skin weights a whole-section edit (restrict_skeletal_mesh_influences, offset_section_outward) saved to its snapshot file before writing. The snapshot names its mesh, LOD and profile; every vertex and bone in it is checked before anything is written, and the weights are restored exactly. Rebuilds and saves the mesh, and returns a rollback with a snapshot of what it overwrote.", "restore_skeletal_mesh_snapshot"),
    measure_section_penetration: specBp("read", "Find the garment vertices of a SkeletalMesh that lie inside its body: garmentSection against the union of bodySections, both render sections of one source LOD. A vertex is inside when it sits behind the body surface at its closest point. Measures the reference pose, or the pose of animationPath at time, skinned on the CPU. Returns penetratingCount, maxDepthCm and meanDepthCm, and the penetrating vertices deepest first (vertexId, depthCm, position, surfacePoint), paged with offset and limit (default 100). Read-only.", "measure_section_penetration"),
    offset_section_outward: specBp("mutate", "Move the garment vertices of a SkeletalMesh out of its body: every garmentSection vertex inside the bodySections, or closer to them than clearance (cm, default 0.5), moves out along the body surface normal at its closest point. smoothingIterations spreads each move over the vertex's garment neighbours without shortening a required move, so the garment stays one surface, and the measure-and-move rounds repeat up to maxIterations. Works on the reference pose and edits the source geometry, so the rebuild keeps it; skin weights are unchanged. Re-measures the stored result and returns penetratingBefore, penetratingAfter, movedVertices and maxMoveCm. dryRun plans without writing. Saves by default; the original positions go to a snapshot file, and the rollback is restore_skeletal_mesh_snapshot with it.", "offset_section_outward"),
    unbind_cloth_from_section: specBp("mutate", "Remove the clothing asset bound to one render section. The engine unbinds per LOD, so other sections of that LOD bound to the same asset are released too and listed in releasedSections. A section with no binding is a no-op. Saves the mesh; rolls back by rebinding (#1139).", "unbind_cloth_from_section"),
    set_cloth_config:     specBp("mutate", "Set properties on a clothing asset's Chaos cloth config via reflection (#595).", "set_cloth_config"),
    create_clothing_from_section: specBp("mutate", "Create a clothing asset from one render section's geometry, as the skeletal mesh editor's Create Clothing Data from Section does, through the engine's clothing asset factory. The section keeps rendering unless removeFromMesh is true, which disables it as the editor's Remove from Mesh does; a section already bound to clothing is refused until it is unbound. physicsAssetPath (or physicsAsset) supplies collision. bind=true binds the new asset to the same section through the verified bind. For a proxy, create with removeFromMesh=true and bind the result to the garment's section with bind_cloth_to_section; the engine maps every render vertex of that section to the proxy, reported as clothMappingVertexCount. Returns the asset's name, class, vertexCount, lodCount, pointWeightMaps and lodMap. A clothing asset of the same name on the mesh is returned unchanged. Saves the mesh; rolls back with remove_clothing_asset (#2173).", "create_clothing_from_section"),
    set_cloth_weight_map: specBp("mutate", "Write a cloth point weight map (MaxDistance, BackstopDistance, BackstopRadius, AnimDriveStiffness, or a Chaos target such as EdgeStiffness) without painting. fill sets every vertex, weights sets all of them in vertex order, vertexWeights sets chosen ones, and regions set the vertices that meet every selector a region gives: bones (summed skin weight at least minWeight), axis with above and/or below, a boxMin/boxMax box, or a sphere of radius around center, nearBone or nearSocket, with an optional falloff in cm. They apply in that order, so fill 0 to pin the garment and then a region of 3 frees the hem. Values are checked against the map's range (distances 0 or more, blend maps 0 to 1). The simulation mesh's map is read back and must match; returns changedCount, min and max. Saves the mesh; rolls back to the previous values (#2174).", "set_cloth_weight_map"),
    read_cloth_weight_map: specBp("read", "Page through one cloth point weight map's per-vertex values, as the simulation mesh holds them: min, max, mean, zeroCount, and weights from offset (limit per page, nextOffset while more remain). includePositions adds each vertex's component-space position, which is the space set_cloth_weight_map's regions use. maskInSync says whether the painting mask matches (#2174).", "read_cloth_weight_map"),
    remove_clothing_asset: specBp("mutate", "Unbind a clothing asset from every section and remove it from the mesh, so its name is free for a new one. Lists the sections it was bound to; a name the mesh does not carry is a no-op. Saves the mesh. The asset's simulation data is not kept, so there is no rollback (#2173).", "remove_clothing_asset"),
    export_texture:       withInlineImage(specBp("mutate", "Export a Texture2D to a PNG on disk (for inspection or external diffing) (#697). inline=true, or a longest-edge size in pixels, also returns the written image as image content, scaled down when larger.", "export_texture"), ["path"]),
    compare_textures:     specBp("read", "Compare two Texture2D assets by dimensions, pixel format, and source-content identity (FTextureSource id) - tells you whether an authored texture actually changed without offline pixel-diffing (#697).", "compare_textures"),
    import_texture_batch: specBp("mutate", "Batch import PNGs and other images with per-file preset=normal|masks|color and settings. Normal maps use linear Normalmap compression without green flip; packed masks use linear Masks; color uses sRGB. Per-file lodGroup, maxTextureSize, compressionSettings, sRGB, neverStream and flipGreenChannel override presets. All entries preflight before import; dryRun writes nothing. Saves after applying settings and returns per-item importedAssets, readBack and saved. Rollback deletes new textures only; replaced pixels require a backup.", "import_texture_batch"),
    reimport:             specBp("mutate", "Reimport an imported asset from its source file, or from filePath, which is recorded as its new source. A texture keeps its settings: compression, LOD group, sRGB, NeverStream, max size, mip generation, filter and addressing are read before the reimport and any the reimport changed are put back (preserveSettings=false skips that). For a texture the response carries settingsBefore, settingsAfter, restoredSettings (what the reimport changed and was undone) and sourceSizeBefore/sourceSizeAfter, the source pixel dimensions. The package is left dirty and unsaved unless save=true; packageDirty reports it.", "reimport_asset"),
    read_datatable:       specBp("read", "Read DataTable rows as structured JSON (struct fields come back as objects). rowNames returns exactly the named rows in the order given, matched like FindRow (case-insensitive), and lists names the table lacks in missingRowNames instead of failing; rowFilter is a substring match instead. columns narrows each row to its Name and the named top-level row-struct fields, which is how one field is read across every row of a wide table; an unknown name is refused with the row struct's field list, and the response echoes the resolved columns. A large table overflows the response inline: pass outputPath to write the rows (after rowNames, rowFilter and columns) to a file as a JSON array instead. The response then carries outputPath (resolved absolute path), rowCount, bytes, rowStruct and totalRowCount, with no rows or rowNames. A relative outputPath resolves under the project's Saved/, missing folders are created and an existing file is overwritten.", "read_datatable"),
    create_datatable:     specBp("mutate", "Create DataTable. With csvString or a .csv filePath it is filled from that CSV by the engine's CSV importer, with the DataTable Options dialog's ignoreExtraFields, ignoreMissingFields and importKeyField, and no dialog; the importer's problems are returned as problems.", "create_datatable"),
    reimport_datatable:   specBp("mutate", "Replace a DataTable's rows from JSON (jsonString, jsonPath) or CSV (csvString, a .csv filePath). CSV goes through the engine's CSV importer with the DataTable Options dialog's ignoreExtraFields, ignoreMissingFields and importKeyField, set on the table as the dialog sets them, and never raises the dialog. The importer's problems are returned as problems and fail the call.", "reimport_datatable"),
    clone_datatable_rows: specBp("mutate", "Clone DataTable rows in one call: clones=[{sourceRow, rowName, overrides?}]. Copies native row memory before applying nested or dotted struct overrides, preserving omitted fields and references. All source rows must exist and all destination names must be unused; the full batch is validated before mutation. dryRun returns proposedRows; writes return rows with fields read back, clonedCount, rowCount, saved and persisted. Uses one editor undo transaction; rollback removes the cloned rows with the same save policy and is marked lossy because row change hook side effects cannot be reversed.", "clone_datatable_rows"),
    set_datatable_row:    specBp("mutate", "Append or overwrite a single DataTable row. row carries row-struct fields, and a partial update merges with the existing row. Idempotent; rollback restores the prior row (#437).", "set_datatable_row"),
    add_datatable_row:    specBp("mutate", "Alias for set_datatable_row (#437).", "add_datatable_row"),
    update_datatable_row: specBp("mutate", "Alias for set_datatable_row; partial update merges with existing row (#437).", "update_datatable_row"),
    remove_datatable_row: specBp("mutate", "Remove a DataTable row with rowName, or several with rowNames in one transaction. Idempotent: alreadyDeleted=true when all selected rows are absent. save defaults to true; save=false keeps removal in memory, including clone_datatable_rows rollback. rowNames or save=false runs remove_datatable_rows; a single saved removal returns its set_datatable_row inverse.", "remove_datatable_row"),
    remove_datatable_rows: specBp("mutate", "Remove the named DataTable rows in one undoable transaction and leave every other row as it was. Names the table lacks are reported in missingRowNames rather than failing the call. Every kept row is checked afterwards for its place and value; if one changed, the whole table is restored and nothing is saved. dryRun returns wouldRemove and rowCountAfter. Rollback re-adds the removed rows with fill_datatable_from_json; editor undo restores them in place. Safe on native row structs.", "remove_datatable_rows"),
    get_datatable_row:    specBp("read", "Read one DataTable row's fields without dumping the whole table (#535).", "get_datatable_row"),
    set_datatable_cell:   specBp("mutate", "Write a single field on a single existing row (merges, leaves other cells untouched). Errors if the row doesn't exist (#535).", "set_datatable_cell"),
    set_datatable_cells:  specBp("mutate", "Write many cells across many existing rows in one call, such as relabelling one column on every row. Every cell is validated first (the row exists, the column is a top-level field, the value parses as set_datatable_cell parses it); if any fails, nothing is written and errors[] lists each failing cell. The rest apply in one undo transaction with one Modify/PostEditChange, then every row is re-exported and compared with the export taken before: touched rows may differ only in the requested fields and every other row must be identical, or the write is rolled back and the offending row and field named. Reports changedCells, unchangedCells (already equal), rowsTouched and verified. dryRun validates and reports without writing; save defaults to false; rollback restores the prior values.", "set_datatable_cells"),
    rename_datatable_row: specBp("mutate", "Rename a row key, preserving its values (#535).", "rename_datatable_row"),
    fill_datatable_from_json: specBp("mutate", "Bulk-upsert rows from a {rowName: {field: value}} object without touching unrelated rows (non-destructive, unlike reimport_datatable) (#535).", "fill_datatable_from_json"),
    create_curvetable:    specBp("mutate", "Create CurveTable asset.", "create_curvetable"),
    read_curvetable:      specBp("read", "Read CurveTable rows and keys.", "read_curvetable"),
    list_curvetable_rows: specBp("read", "Alias for read_curvetable.", "list_curvetable_rows"),
    import_curvetable:    specBp("mutate", "Import CurveTable from JSON/CSV string or file.", "import_curvetable"),
    add_curvetable_row:   specBp("mutate", "Add CurveTable row.", "add_curvetable_row"),
    remove_curvetable_row: specBp("mutate", "Remove CurveTable row. Idempotent if missing.", "remove_curvetable_row"),
    rename_curvetable_row: specBp("mutate", "Rename CurveTable row.", "rename_curvetable_row"),
    get_curvetable_keys:  specBp("read", "Read keys from one CurveTable row.", "get_curvetable_keys"),
    set_curvetable_keys:  specBp("mutate", "Replace keys on one CurveTable row.", "set_curvetable_keys"),
    add_curvetable_key:   specBp("mutate", "Add or update one key on a CurveTable row.", "add_curvetable_key"),
    set_curve_keys:       specBp("mutate", "Replace the keys of one channel of a CurveFloat, CurveVector or CurveLinearColor asset. pick it with channel (an index) or channelName (Value, X/Y/Z or R/G/B/A); keys carry time, value and optional interpMode, tangentMode, tangent and tangent weight fields; [] clears the channel. The other channels are left alone. Returns the stored keys and an exact rollback (#1687).", "set_curve_keys"),
    list_textures:        specBp("read", "List textures, cursor-paginated. maxResults is a deprecated spelling of limit.", "list_textures"),
    get_texture_info:     specBp("read", "Read one texture or many via assetPaths: dimensions, MaxTextureSize (maxTextureSize), compressionSettings, lodGroup, sRGB, neverStream, flipGreenChannel, mip count and pixel format.", "get_texture_info"),
    set_texture_settings: specBp("mutate", "Set one texture or many via assetPaths, with preset=normal|masks|color and explicit settings. Supports MaxTextureSize (maxTextureSize), compressionSettings including Masks, lodGroup, sRGB, neverStream and flipGreenChannel. Validates every texture before mutation; dryRun previews, save defaults false. Returns previousSettings and readBack per texture, saved, and a rollback restoring the previous settings. Each material node sampling a changed texture is set to the sampler type the texture now needs (fixSamplers, default true), and every material reading the textures recompiles once with its instances: samplerFixes and recompiledMaterials report it, instanceSamplerConflicts lists instance overrides left disagreeing with their parent's sampler, and a material that still does not compile fails the call (#1994).", "set_texture_settings"),
    create_stringtable:   specBp("mutate", "Create a StringTable asset.", "create_stringtable"),
    read_stringtable:     specBp("read", "Read StringTable entries and keys: each entry's key, sourceString and metadata ({id: value}).", "read_stringtable"),
    list_stringtable_keys: specBp("read", "List StringTable keys.", "list_stringtable_keys"),
    get_stringtable_entry: specBp("read", "Read one StringTable entry: its sourceString and metadata ({id: value}).", "get_stringtable_entry"),
    set_stringtable_entry: specBp("mutate", "Create or update one StringTable entry. Pass sourceString, or value as a second spelling of it.", "set_stringtable_entry"),
    remove_stringtable_entry: specBp("mutate", "Remove one StringTable entry. Idempotent (alreadyDeleted=true if missing).", "remove_stringtable_entry"),
    set_stringtable_entry_metadata: specBp("mutate", "Set one metadata value (metaDataId, e.g. Comment, to metaDataValue) on an existing StringTable entry. The same value again reports unchanged; the rollback restores the previous value or removes a new one.", "set_stringtable_entry_metadata"),
    remove_stringtable_entry_metadata: specBp("mutate", "Remove one metadata value from a StringTable entry. Removing one that is not there reports alreadyRemoved; the rollback sets it back.", "remove_stringtable_entry_metadata"),
    get_text_localization: specBp("read", "Read how a Text property is localized: its text, sourceString, namespace (without the package marker), packageNamespace, key, or the stringTableId and stringTableKey it references, plus isCultureInvariant and isLocalizable. propertyName may dot through structs; widgetName picks a widget in a Widget Blueprint's tree, and a Blueprint asset means its class defaults.", "get_text_localization"),
    set_text_localization: specBp("mutate", "Set a Text property's namespace, key and/or source string (each defaults to its current value; the package namespace is kept, as the details panel does), or point it at a string table entry with stringTableId (asset path or id) and stringTableKey. Same addressing as get_text_localization. A Widget Blueprint is compiled; the asset is saved. The rollback restores the previous namespace, key and source, or string table reference.", "set_text_localization"),
    import_stringtable:   specBp("mutate", "Import StringTable entries from CSV.", "import_stringtable"),
    import_stringtable_csv: specBp("mutate", "Import or refresh a String Table from a CSV that is the canonical source, using Unreal's own String Table CSV importer. The CSV is parsed into a throwaway table and checked against expectedKeys FIRST, so a malformed file or a key set that does not match leaves the asset untouched and comes back with missingKeys/unexpectedKeys instead. replaceExisting=true prunes entries the CSV no longer carries, which is what makes the CSV canonical rather than additive; the prune runs after a successful merge so a bad parse can never empty the table. Returns addedKeys, updatedKeys, removedKeys, entry counts and an explicit persisted/saved plus persistError, so a write that did not reach disk is never reported as a success. A relative csvPath is read against the project directory (#978).", "import_stringtable_csv"),
    add_input_mapping:    gameplaySpecBp("mutate", "Append an Enhanced Input key mapping to an InputMappingContext (InputAction + key by name string e.g. 'Mouse2D','LeftMouseButton'). Idempotent on (action,key). For modifiers/triggers use gameplay(set_mapping_modifiers). Same as gameplay(add_imc_mapping) (#525). Returns saved, persisted, packageDirty, packageName, and persistError when not persisted.", "add_imc_mapping"),
    remove_input_mapping: gameplaySpecBp("mutate", "Remove an IMC key mapping. Same as gameplay(remove_imc_mapping) (#525). Returns saved, persisted, packageDirty, packageName, and persistError when not persisted.", "remove_imc_mapping"),
    list_input_mappings:  gameplaySpecBp("read", "List an IMC's key->action bindings with triggers/modifiers, each with its class and property values (Negate X/Y/Z, SwizzleAxis Order). Same as gameplay(read_imc) (#525).", "read_imc"),
    add_socket:           specBp("mutate", "Add socket to StaticMesh or SkeletalMesh. SkeletalMesh writes mesh-local sockets by default; pass a Skeleton asset path to edit skeleton-level sockets. Idempotent on socket name; pass onConflict='update' to overwrite an existing socket's transform with the supplied relativeLocation/relativeRotation/relativeScale (#412).", "add_socket"),
    remove_socket:        specBp("mutate", "Remove socket by name.", "remove_socket"),
    list_sockets:         specBp("read", "List sockets on a mesh (StaticMesh or SkeletalMesh). SkeletalMesh results include mesh-local sockets plus assigned Skeleton sockets, each with source='mesh' or source='skeleton'. Every skeletal socket also carries componentTransform {location, rotation, scale}: its transform in component space at the reference pose (the SkeletalMesh's pose for a mesh, including its Skeleton's sockets; the Skeleton's own for a Skeleton asset, named in componentTransformPose), so no actor is needed to see where a socket sits. A socket whose bone is missing from that skeleton returns componentTransformError instead.", "list_asset_sockets"),
    set_socket_transform: specBp("mutate", "Update an existing socket's relative transform on StaticMesh or SkeletalMesh. Pass any subset of relativeLocation/relativeRotation/relativeScale; omitted fields stay at their current values. Errors if the socket does not exist (use add_socket to create). Common after FBX import when SOCKET_* empties land with scale=(100,100,100) (#412).", "set_socket_transform"),
    set_property:         specBp("mutate", "Assign a different skeleton to an existing SkeletalMesh with propertyName=Skeleton and value set to the skeleton object path; save controls persistence. Use edit_collection_entry to clone a keyed array element or patch one TMap entry. Set a UPROPERTY on any loaded asset (Material, DataAsset, DataTable, SubsurfaceProfile, etc.) using a dotted path. Blueprint paths resolve to the generated-class CDO so you can author its defaults + Instanced sub-object arrays (#568). Walks nested structs, array elements by index (`Rules[1]`) or by key (`Rules[Id=Axe]`: exactly one element's Id must equal Axe, else the error lists the ids), and instanced subobjects internally - no more read-modify-write copies (e.g. `settings.mean_free_path_distance` on a UMaterial, or `Config.Traits[1].Params.Field` on a config asset #527). Value goes through MCPJsonProperty::SetJsonOnProperty so JSON null clears object refs, structs accept {x,y,z}, arrays/maps round-trip. TMap values take { \"Key\": value } or, for struct keys, [{ key: {...}, value: ... }]; a write that cannot store every entry fails and leaves the old value untouched (#820). The write is saved to the package by default and the result reports persisted plus the package name; a write that could not reach disk (save=false, a protected mount, a read-only file, a refused save) comes back with persisted=false and persistError naming the reason instead of a bare success that reverts on the next editor start (#931) (#420). With save=false, nested array field writes stay in memory, leave the package dirty, and support editor undo; rollback restores the old value with the same save option. An Instanced or EditInlineNew object property takes {instanceClass, properties}: a new subobject of that class is created with the owning object as its outer and its fields set from properties, e.g. RootMotionModifier = {instanceClass: \"RootMotionModifier_Scale\", properties: {Scale: {x:0,y:0,z:0}}} (#1292). An array of structs is written whole or per element (PropTypes[1].Modes = [{Key, DisplayName, bInCycle}, ...]); struct members match by C++ name, display name, or the Python spelling (display_name, in_cycle) (#1370). For example, `Profiles[Id=Primary].Presentation.Mesh` sets a field on the array element whose Id equals Primary. resolvedPropertyName and the rollback carry the numeric index matched, even when the write changes the key itself. A nested key such as `[Meta.Id=Foo]` also works.", "set_asset_property"),
    edit_collection_entry: specBp("mutate", "Update or clone one struct array element or TMap entry on a data asset, selected by entryKey. Arrays also need keyField (for example WeaponId); maps use their actual reflected key type. newKey clones to an unused key, while omitting it patches the existing entry. overrides accepts nested objects and dotted struct fields, preserving omitted fields. Validates before mutation; duplicate or missing keys fail. dryRun returns proposedValue; writes return value read back, count, saved and persisted. Rollback restores the whole collection, so replay before further collection edits. Instanced subobject cloning is refused.", "edit_collection_entry"),
    append_array_elements: specBp("mutate", "Append one or more JSON values to a reflected TArray without replacing existing entries. Supports dotted property paths plus native and user-defined USTRUCT elements. All elements are validated before mutation; returns appended indices and rollback data. The append is saved to the package by default and reports persisted / persistError the same way set_property does (#931); rollback preserves the same save option, so an unsaved append can be restored without writing to disk. Keyed paths such as `Profiles[Id=Foo].Items` select one nested array; resolvedPropertyName and the rollback use its numeric path. unique=true skips a value the array already holds (or an earlier element of the batch adds), compared the way the property type compares, and reports skippedElements; when every value is present nothing is written or saved (#1659). The response carries value, the array read back.", "append_asset_array_elements"),
    remove_array_elements: specBp("mutate", "Remove elements from a reflected TArray by indices (each must exist) or by elements (every entry matching one of the values goes), keeping the order of the rest. Supports dotted and keyed property paths. Validates before mutation; returns removedIndices, previousValue and value read back, saves by default with persisted / persistError like set_property, and a rollback that restores the whole array with the same save option. A value that matches nothing removes nothing and writes nothing (#1659).", "remove_asset_array_elements"),
    bulk_set_properties:  { ...specBp("mutate", "Set dotted UPROPERTY paths (indexed `Rules[1].X` or keyed `Rules[Id=Axe].X`, keys matched once in preflight) on as many as 500 assets in one preflighted batch. Every asset, path, and value is validated before anything is mutated, and every submitted item comes back with its own ok/status/error, so a bad path in item 300 never hides the other 499 verdicts. Default is all-or-nothing: any preflight rejection aborts before a single UObject is touched. Pass continueOnError to apply the items that did pass and keep the rejects reported alongside them. Returns per-property readback, aggregate counts, targeted save results, and a replayable rollback payload covering only the writes that landed. Each property readback reports resolvedPropertyName; apply and rollback use the numeric path matched during preflight.", "bulk_set_asset_properties"), writes: writesEntries("items", "assetPath") },
    bulk_read_properties: specBp("read", "Read the SAME properties off many assets in one call, filtered and aggregated in the editor. read_properties answers one asset per call, which turns a library-wide question (concurrency settings across 582 sound assets, cull distances across 201 foliage types) into a loop. Select with assetPaths or with directory narrowed by classNames; propertyNames accepts dotted paths into nested structs (e.g. 'CullDistance.Max') and array elements by index or by field value (e.g. 'Profiles[Id=Foo].Mesh'; each row's resolvedPropertyNames gives the index matched and missingReasons says why a selector matched no element or several), and a Blueprint path reads its generated-class CDO. Predicates, groupBy and countBy all evaluate here: filtering happens before anything crosses the wire, with the same operators as level(query_components). Absent and null are reported separately, because 'this class has no such property' and 'this property is unset' are different findings; suspect is true for either, and suspectOnly returns just those rows. Never writes, and reports dirtiedPackages (#909).", "bulk_read_asset_properties"),
    set_texture_settings_by_type: specBp("mutate", "Apply the canonical (compressionSettings, sRGB, LOD group) combo to every texture in each group: normal -> Normalmap, grayscale -> Grayscale, baseColor -> Default sRGB, hdr -> HDR (#421). Material nodes sampling the textures get the same sampler fix and recompile as set_texture_settings (fixSamplers, default true), left unsaved like the textures (#1994).", "set_texture_settings_by_type"),
    create_interchange_pipeline: specBp("mutate", "One-call factory for a UInterchangeGenericAssetsPipeline asset with the 15-property mesh-import boilerplate already applied (RecomputeNormals=false, MikkTSpace=true, HighPrecisionTangents=true, BuildNanite=false, CreatePhysicsAsset=false, etc.) (#421).", "create_interchange_pipeline"),
    reload_package:       specBp("mutate", "Force reload an asset package from disk.", "reload_package"),
    health_check:         specBp("read", "Diagnose stuck-unloadable asset. Returns onDisk/inRegistry/isLoaded/canLoad/isStuck flags so an agent can detect the half-shutdown state where load returns null but the file exists (#279).", "asset_health_check"),
    force_reload:         specBp("mutate", "Aggressive reload from disk: closes open editors, reloads the package (rebuilding a Blueprint's class and CDO so container properties come back fresh, not just scalars), and reports objectReplaced. Refuses a dirty package unless discardUnsaved=true, and fails loudly when the editor would not release the old object rather than serving stale values (#279/#820). assetPaths reloads up to 500 assets in one pass, so a material and its instances are re-read together; the whole set is validated first (a missing or unsaved package refuses the call before anything is released) and each asset reports under results (#1645).", "force_reload_asset"),
    export:               specBp("mutate", "Export static or skeletal meshes to FBX, Texture2D to PNG, or MaterialInstance parameters to JSON for a DCC round-trip. Material JSON includes parent lineage, scalar/vector/texture overrides and resolved parameter values. DataTable and CompositeDataTable require .json or .csv; format overrides their serializer. Relative outputPath resolves against the project directory; missing folders are created. replaceExisting defaults true; dryRun writes no file. Returns outputPath, assetClass, bytes, and material readBack or table rowCount. Overwritten files require a backup.", "export_asset"),
    search_fts:           specBp("read", "Ranked asset search (token-scored over name/class/path). Every match is scored and the ranked list is paged, so the top page is a page rather than the whole answer. maxResults is a deprecated spelling of limit.", "search_assets_fts"),
    reindex_fts:          specBp("mutate", "Rescan a content path so newly added assets on disk become searchable by search_fts.", "reindex_assets_fts"),
    quick_search:         specBp("read", "Keystroke-speed ranked search over assets, actors in the open level, and files under Source/ and Config/. Every word must match a name, class or path token (exact, prefix, substring, or the letters of the name in order). A leading BP_, M_, DT_ (any short prefix ending in _) keeps names with that prefix; actor:, asset: or file: keeps one kind. Each row has kind, path, name, class, a one-line summary and score; assets also carry objectPath. Assets come from an in-memory index kept current by Asset Registry add, rename and delete events, so no reindex is needed. Returns totalMatched, matchedByKind, indexedAssets, scannedActors, indexedFiles and elapsedMs; paged with cursor and limit.", "quick_search"),
    semantic_search:      specBp("read", "Natural-language asset search through Epic's Semantic Search plugin (UE 5.8+, experimental, off by default): the query is embedded by the configured provider (Loci or an OpenAI-compatible endpoint) and matched against the plugin's hybrid vector and keyword index. Returns results ranked by score, each with objectPath, name, class, vectorDistance and keywordScore. directory narrows to one folder; maxDistance overrides the plugin's VectorDistanceCutoff. Refuses with semantic_search_provider_not_configured, naming what is missing, when no provider can answer; check semantic_search_status first.", "semantic_search"),
    semantic_search_status: specBp("read", "Report whether Epic's Semantic Search can answer: pluginLoaded, provider and providerConfigured (with providerNote saying what is missing), providerRegistered, embeddingDimension, initialized, indexingInProgress, indexedPaths, and index stats (vectorCount, keywordCount, supportedAssetCount, failedCount, indexing). available=false with errorCode and reason when it cannot. Never errors.", "semantic_search_status"),
    semantic_search_index: specBp("mutate", "Queue assets for Semantic Search's index: assetPaths (object or package paths) indexes those, otherwise every asset in the plugin's indexed folders, and force=true clears the index and rebuilds every embedding. Returns at once with started, queuedAssetCount and the index stats; indexing runs in the background (watch semantic_search_status). Requires a configured provider, like semantic_search.", "semantic_search_index"),
    get_referencers:      specBp("read", "Batch reverse dependency lookup for packages (or one packagePath). includeDetails follows Blueprint referencers up to maxDepth and reports maps, external actor packages, Blueprint paths and one shortest route per package. includeMeshInfo adds bounds, material slots, skeleton, sockets and static mesh collision setup. Returns referencersByPackage and detailsByPackage. Uses saved registry references; runtime-only and unsaved references are outside its scope.", "get_asset_referencers"),
    get_dependencies:     specBp("read", "Forward dependency lookup (what packages this asset references) (#588). Returns {dependenciesByPackage, totalDependencies}.", "get_asset_dependencies"),
    list_skeleton_bones:  specBp("read", "List bones (names + rest-pose local and component-space transforms) from a SkeletalMesh or Skeleton asset, no live actor needed (#593). Returns {bones, boneCount, sourceKind, scaleSummary}. scaleSummary covers every bone whatever the page: bonesWithNonUnitLocalScale, min/maxComponentScale, rootScale and up to 32 scaledBones. limit pages the bones and offset starts the page; nextOffset is set while more remain. includeBones=false returns the summary alone (#1201).", "list_skeleton_bones"),
    get_primary_asset_ids: specBp("read", "Enumerate AssetManager-registered FPrimaryAssetIds (verify a primary-asset registration) (#579). Returns {primaryAssetIds:[{primaryAssetId, type, name, assetPath}], count, total}.", "get_primary_asset_ids"),
    // v1.0.0-rc.2 - #155 (asset gaps)
    set_sk_material_slots: specBp("mutate", "Set materials on a USkeletalMesh by slot name or slotIndex (bypasses the blueprint override-materials path that UE's ICH silently reverts).", "set_sk_material_slots"),
    diagnose_registry:    specBp("read", "Scan a content path and compare disk vs AssetRegistry (including in-memory pending-kill entries). Returns onDiskCount, inMemoryIncludedCount, ghostCount and paths.", "diagnose_registry"),
    get_mesh_bounds:      specBp("read", "Get StaticMesh OR SkeletalMesh bounding box. Returns min, max, boxExtent, boxCenter, meshKind (#193/#351).", "get_mesh_bounds"),
    get_mesh_info:        specBp("read", "One-call static or skeletal mesh summary: boundsOrigin, boundsExtent, materialSlots (index, slotName, materialPath, isDefaultFallback), sockets (mesh and skeleton sockets), socketCount, skeletonPath, LOD/vertex counts and heightM.", "get_mesh_info"),
    read_import_sources:  specBp("read", "Read AssetImportData source filenames on an imported asset (StaticMesh, SkeletalMesh, Texture, Animation, etc.). Returns sources[] of {relativeFilename, absolutePath, timestamp, fileHash, displayLabelName} (#270).", "read_import_sources"),
    get_mesh_collision:   specBp("read", "Inspect StaticMesh collision setup. Returns collisionTraceFlag, hasSimple/ComplexCollision, element counts, the boxes, spheres and capsules as shapes[] in the form set_mesh_simple_collision takes, and bodySetupGuid, the GUID a SplineMeshComponent compares to decide its collision copy is stale (#177).", "get_mesh_collision"),
    get_static_mesh_geometry: specBp("read", "Capture immutable StaticMesh geometry from an explicit sourceModel or renderData LOD. Page vertices, corners and oriented triangles with all UV channels, normals, tangents, binormal signs, RGBA and material groups; loose vertices and corners are retained. Source data is unbuilt; Nanite render data is its fallback LOD, never cluster geometry. First call returns snapshotId and contentRevision; reuse snapshotId for every table/page. Cached pages describe capturedUtc, not current asset state; omit the ID at offset 0 for a fresh capture after edits. No silent recapture on expiry. Maximum 512 elements per page, 128 MiB per capture, 4 captures/256 MiB cached, 300 seconds idle lifetime. Includes capture-time build, Nanite, collision and material metadata. dumpToFile streams the complete snapshot in one call to a new JSON file (1 GiB export cap), returning only a receipt; outputPath follows the Saved/ dump convention and existing destinations are refused. Omit paging parameters for export.", "get_static_mesh_geometry"),
    get_mesh_geometry:    specBp("read", "Read actual vertex data off a StaticMesh OR SkeletalMesh: per-section positions, uvs, normals and triangle indices, from the engine's render data (no ProceduralMeshComponent plugin needed). Triangle indices are section-local, so they index that section's own positions array; add baseVertexIndex for LOD-global indices. Over 20000 vertices inline is refused - pass dumpToFile to write the full data to a JSON file instead, or narrow with sectionIndex (#948/#926/#953).", "get_mesh_geometry"),
    measure_mesh_geometry: specBp("read", "Measure a StaticMesh OR SkeletalMesh LOD: bounds, dimensions, surfaceArea, volume, triangleCount, vertexCount, isClosed, isManifold, boundaryEdgeCount, nonManifoldEdgeCount. surfaceArea and volume are NAMED fields, never a positional pair (the engine's get_mesh_volume_area returns them in the order opposite to its name, #938). Vertices are welded by position before topology analysis so a UV seam does not read as a hole (#938/#953).", "measure_mesh_geometry"),
    read_uv_channels:     specBp("read", "Report every UV channel of a StaticMesh or SkeletalMesh LOD: bounds, UV area, unit-square coverage, overlap fraction and the triangles involved, island count, degenerate islands, seam edges, out-of-range and flipped triangles, plus which channel LightMapCoordinateIndex points at and the LOD's lightmap build settings. This is the verification half of the UV surface: every other UV action reports the same channel block after it writes, so a change can be checked rather than trusted. Overlap and coverage are RASTERISED at rasterSize rather than tested exactly, and the result says so via overlapMethod.", "read_uv_channels"),
    set_uv_channel_count: specBp("mutate", "Add, remove, resize or copy a UV channel. Channel count is a mesh-description attribute with no UPROPERTY, so asset(set_property) cannot reach it. Setting the count it already has returns existed=true and skips the rebuild. Growing has an exact inverse and the rollback restores it; remove and copy-over-existing DESTROY coordinates, so those report rollbackRestoresChannelCountOnly rather than pretending the undo is complete.", "set_uv_channel_count"),
    unwrap_uvs:           specBp("mutate", "Auto-unwrap and pack islands into one channel via Geometry Script, adding the channel if it does not exist. It converts the LOD to a DynamicMesh and back, so the WHOLE LOD is rewritten rather than only its UVs; the result says so. Pass backupToChannel for a lossless rollback, otherwise only the channel count is restorable. Without the Geometry Script plugin it returns reason='geometry_scripting_unavailable' naming what to enable instead of failing opaquely.", "unwrap_uvs"),
    transform_uvs:        specBp("mutate", "One action for every UV transform: the whole channel, chosen islands, triangles facing a direction, or one material slot, plus flips. The filter is the only thing that varies, so the maths lives in one place rather than in four near-identical actions. Edits the mesh description directly, touching nothing but the UV channel, and emits an EXACT inverse as its rollback. A zero scale component is refused because it has no inverse; an identity transform returns existed=true without rebuilding.", "transform_uvs"),
    generate_lightmap_uvs: specBp("mutate", "Apply the lightmap build settings AND run UStaticMesh::Build AND read the result back. Deliberately not a setter: bGenerateLightmapUVs, SrcLightmapIndex, DstLightmapIndex and LightMapCoordinateIndex are plain UPROPERTYs that asset(set_property) already writes, and writing them does NOTHING until the mesh rebuilds. That rebuild is the whole point. Returns the channel the build actually produced with its overlap and island report, and fails loudly when the channel did not appear. StaticMesh only. Rollback restores the settings, not the generated coordinates.", "generate_lightmap_uvs"),
    export_uv_layout:     withInlineImage(specBp("mutate", "Render one UV channel to a PNG under Saved/UVLayouts: white wireframe, one hue per island, red where two triangles share a texel, yellow unit-square border. Returns the file path plus the same channel statistics read_uv_channels reports, so the picture and the numbers describe the same rasterisation. Use it to SEE why a lightmap bake is wrong instead of inferring it from counts. inline=true, or a longest-edge size in pixels, also returns the written image as image content, scaled down when larger.", "export_uv_layout"), ["outputPath"]),
    check_uvs:            specBp("read", "One-call UV health report, the same idiom as measure_mesh_geometry. Flags a missing lightmap channel, a LightMapCoordinateIndex that disagrees with the build's DstLightmapIndex, overlap in the lightmap channel over budget, lightmap UVs outside 0..1, empty or degenerate channels and islands, and flipped triangles, each with a severity and the action that fixes it. Out-of-range UVs OUTSIDE the lightmap channel are reported as info rather than a fault, because tiling is legitimate there.", "check_uvs"),
    apply_mesh_simplify:  specBp("mutate", "Reduce a StaticMesh's triangle count while keeping its silhouette, through Geometry Script. Nine strategies because 'simplify' means different things: a target triangleCount or vertexCount, a geometric tolerance (the furthest the surface may drift), an edgeLength, a fast cluster-based edgeLength, a structural collapse of coplanar regions (planar) or of PolyGroup faces (polygroup), and the editor's own reducer (editorTriangleCount, editorVertexCount). NOT reachable through asset(set_property): a StaticMesh's LOD reduction settings build a NEW LOD, they never rewrite LOD 0's source geometry, and no UPROPERTY means 'collapse this mesh to 500 triangles'. Writes a SEPARATE asset by default (outputPath, or '<assetPath>_Simplified'), whose rollback is a complete delete; inPlace=true overwrites the source and reports that its edit has no inverse, with backupPath as the escape. Idempotent: a mesh already at or under the target reports changed=false and is not rewritten. Needs the Geometry Script engine plugin, and without it returns reason='geometry_scripting_unavailable' naming what to enable.", "apply_mesh_simplify"),
    apply_mesh_remesh:    specBp("mutate", "Rebuild a StaticMesh's triangulation at a uniform or adaptive density. Different from apply_mesh_simplify: simplify only removes triangles, remesh splits AND collapses AND flips edges to reach an even edge length, which is what a mesh needs before deformation, baking, or a convex decomposition that would otherwise follow the original triangulation's bias. Writes a SEPARATE asset by default ('<assetPath>_Remeshed'). Deliberately NOT idempotent and says so in repeatIsIdempotent: remeshing a remeshed mesh keeps moving vertices, so a repeat is a second edit rather than a no-op, which is why the separate-output default matters here more than anywhere else. Needs the Geometry Script engine plugin.", "apply_mesh_remesh"),
    apply_mesh_mirror:    specBp("mutate", "Reflect a StaticMesh across a plane, optionally cutting away the far side first and welding the seam. This is the 'model half of it and mirror' workflow, and it is real geometry rather than a negative component scale, which inverts the winding and lights wrong; no UPROPERTY on a StaticMesh mirrors its source geometry. Name the plane with axis=x|y|z through planeOrigin, or axis=custom with an explicit planeNormal. Writes a SEPARATE asset by default ('<assetPath>_Mirrored'). NOT idempotent and says so: mirroring a mirrored mesh doubles it again rather than returning the original. Needs the Geometry Script engine plugin.", "apply_mesh_mirror"),
    apply_mesh_hole_fill: specBp("mutate", "Close every open boundary loop on a StaticMesh so it becomes watertight, which is what a boolean, a voxel operation, a convex decomposition and a physics conversion all require and the most common reason those fail. WELDS FIRST by default: a great many 'holes' are not holes but duplicated vertices along a seam that no fill can close, and running the fill alone on such a mesh reports zero holes filled while the mesh stays open. Genuinely idempotent: a mesh with nothing left to fill reports existed=true and is not rewritten. Reports filledHoles, failedHoleFills, weldedOpenEdges and the before/after open-border-edge counts, so 'watertight now' can be verified rather than assumed. Needs the Geometry Script engine plugin.", "apply_mesh_hole_fill"),
    set_mesh_simple_collision: specBp("mutate", "Write explicit simple collision shapes onto a StaticMesh: boxes, spheres and capsules by center, rotation and size in the mesh's local space, the half generate_mesh_collision does not cover since it derives shapes from the mesh. A box's extent is the FULL length along each axis (the FKBoxElem X/Y/Z values), not a half extent; a capsule's length is the straight section, so its height is length + 2 x radius. replace=true (default) removes every existing simple shape, convex hulls included, before writing; false appends. Does what the editor's own collision tools do so dependents see the change: Modify, write AggGeom, InvalidatePhysicsData (a NEW BodySetupGuid) and CreatePhysicsMeshes, PostEditChange the mesh, then recreate the physics state of every loaded component using it. The GUID is the point: a SplineMeshComponent keeps its own copy of the mesh's collision and rebuilds it only when the mesh's BodySetupGuid differs from the one it cached, so a direct AggGeom write leaves every spline copy with the old collision. The rebuilt spline copies are not saved; level(resave_mesh_users) saves them. Returns previousShapes and shapes, previousCounts and counts, the previous and new collisionTraceFlag and bodySetupGuid with guidChanged, componentsRefreshed, saved, persisted and packageDirty, and a rollback that writes the previous shapes back; when the mesh carried convex hulls or other shapes shapes[] cannot express, it says so instead. Writing the shapes already there reports existed=true without rewriting. asset(get_mesh_collision) returns shapes in the same form.", "set_mesh_simple_collision"),
    generate_mesh_collision: specBp("mutate", "Build simple collision shapes for a StaticMesh from its own geometry, or clear them. Eight solver methods from axis-aligned boxes to a full convex decomposition, plus BoundingBox (one box fitted to the whole mesh). Coincident edges are welded first (weldFirst), so a mesh of unwelded faces fits as one island instead of one shape per face. Writing collision refreshes physics only and never rebuilds render data; the result's renderData reports that the mesh is still drawable and repairs it when it is not. NOT reachable through asset(set_property): UBodySetup AggGeom is a UPROPERTY, but what has to go into it is the OUTPUT of a decomposition solver running over the mesh, and there is no value a caller could supply; the shape count and trace flag stay ordinary property writes and asset(get_mesh_collision) is still the read half. Idempotent: generation from the same mesh with the same options is deterministic, so a repeat reports changed=false without rewriting the asset, compared by a structural signature (shape counts per kind, hull vertex counts, trace flag) rather than byte-for-byte. op='clear' is the remove half and needs no plugin at all. A generation that produces zero shapes is reported as a failure naming apply_mesh_hole_fill, not as a success that quietly left the mesh with no collision.", "generate_mesh_collision"),
    apply_mesh_fracture:  specBp("mutate", "Cut a StaticMesh with planes and write each resulting piece out as its own StaticMesh asset, ready to be placed, simulated or destroyed individually. Three patterns: slice (parallel cuts along one axis), grid (cuts along all three) and random (seeded planes through the bounds). WHAT THIS IS NOT: it is not Chaos destruction and produces no UGeometryCollection, because every engine entry point for that carries no UFUNCTION and reflection cannot reach it; the result says so in producesGeometryCollection=false rather than leaving it to be discovered. The source asset is never modified, so the rollback is an exact delete of the pieces it wrote. Seeded, therefore repeatable: onConflict='error' (the default) refuses rather than writing over pieces already there. dryRun lists the cut planes and every path it would write.", "apply_mesh_fracture"),
    audit_hygiene:        specBp("read", "One read-only sweep answering the questions a project accumulates answers to and never gets asked: what nothing references (unreferenced), what references nothing (brokenReferences), what exists twice (duplicates), what breaks the naming convention (naming), and what renames left behind (redirectors). asset(get_referencers) and asset(get_dependencies) answer the first two for ONE named package; this is the project-wide form, which is the one an agent needs. The unreferenced section carries a caveat to read before acting on it: an asset loaded by name from an INI setting, from C++ with a hardcoded path, or from a soft reference resolved at runtime has no package dependency and appears there while being very much in use, so treat it as candidates to review rather than a delete list. Maps, World Partition external actors and Asset Manager primary assets are already excluded for that reason. Duplicate detection by content matches class, file size and saved package hash, which finds a file copied verbatim but NOT a copy saved under a different name (the name is inside the file); duplicateMethod='name' is what catches an asset imported twice into two folders. Naming rules match on the asset's class name, so WidgetBlueprint and AnimBlueprint carry their own prefixes rather than inheriting Blueprint's, and the effective table comes back in rulesApplied. Counts are always complete; only the listings are capped by maxIssues.", "audit_asset_hygiene"),
    bulk_fix_hygiene:     specBp("mutate", "The batched fix-up for the two audit_hygiene findings a machine can act on without deciding something a person should: a name that breaks the convention (fix='naming') and an asset nothing references (fix='unreferenced'). Same preflight shape as bulk_set_properties: every candidate is validated, every candidate gets a status back including the rejected ones, and a failed preflight aborts before anything is touched unless continueOnError. THREE SAFETY RULES that are not the shape: dryRun DEFAULTS TO TRUE and the dry run names every asset with its exact destination; fix='unreferenced' MOVES assets into quarantineFolder by default rather than deleting them, and that move has an exact inverse this call emits as its rollback; and findings are recomputed here rather than taken from an audit, so an asset that gained a referencer since then is skipped with the referencer named. maxFixes caps the batch far below the audit's scan ceiling. Worlds are refused outright, because moving one without migrating its external-actor packages in the same batch orphans every actor in the level; use asset(rename). fix='redirectors' is refused too and points at asset(fixup_redirectors), which already does it properly.", "fix_asset_hygiene"),
    mesh_boolean:         specBp("mutate", "Boolean CSG between two StaticMeshes: union, subtract, intersect, trimInside, trimOutside, newPolyGroupInside, newPolyGroupOutside. The target is the mesh being cut and the tool is what cuts it, each placed by its own optional transform. Writes to a SEPARATE output asset by default (outputPath, or '<targetPath>_<Operation>' when omitted); inPlace=true opts into overwriting the target and is the only destructive form. An existing outputPath is refused unless onConflict='replace'. An empty result is refused and nothing is written unless allowEmptyResult=true, because two meshes that never overlap otherwise report success having deleted everything. Returns triangle and vertex counts for both inputs and the result, plus the written asset's triangles, vertices, LOD count, material slots and bounds, so the operation can be verified rather than trusted. dryRun runs the boolean and reports those counts without writing. Materials and simple collision are copied from the target by default. Needs the Geometry Script engine plugin: without it the call returns reason='geometry_scripting_unavailable' naming what to enable, rather than failing opaquely (#916).", "mesh_boolean"),
    migrate: {
      kind: "handler",
      effect: "mutate",
      editorBound: "Calls the migrate bridge method from a module-level helper, then rescans the destination editor.",
      rawBridgeMethods: { migrate: "mutate" },
      params: {
        optional: ["assetPaths", "assetPath", "toEditor", "destinationContentDir", "includeDependencies", "onConflict", "allowDirty", "dryRun"],
        choices: [{ mode: "exactlyOne", branches: [["assetPaths"], ["assetPath"]] }, { mode: "exactlyOne", branches: [["toEditor"], ["destinationContentDir"]] }],
        notes: {
          assetPaths: "string[]",
          includeDependencies: "default true",
          onConflict: "skip|overwrite, default skip",
        },
      },
      description:
        "Copy assets and their dependencies into ANOTHER project's Content directory - the scripted form of the content browser's Migrate (#760). " +
        "destinationContentDir is the TARGET project's Content folder. " +
        "While this server drives more than one editor, a 'toEditor' parameter is offered as well: name the destination editor and its Content folder is resolved for you and its asset registry rescanned afterwards, so the assets are visible there without a manual rescan (#817). " +
        "The call runs in the editor holding the SOURCE assets, so it pushes assets out of the project it is attached to. " +
        "Unsaved or never-saved assets are refused, because migrate copies files and would otherwise silently omit your edits. " +
        "Every asset is resolved before anything is copied, and the destination is checked for the packages afterwards rather than reporting success on the call returning.",
      destinationEditor: true,
      handler: async (ctx, p) => migrateAssets(ctx, p),
    },
    move_folder:          specBp("mutate", "Move/rename entire content folder with redirector fixup in one transaction. Refused with reason=package_objects_left_behind, before anything moves, when a package in the folder holds an object the move would leave at the old path (#1137) (#192).", "move_folder"),
    create_folder:        specBp("mutate", "Create empty content browser folder(s); path and paths combine. Returns per-path created/existed/failed (#212).", "create_folder"),
    delete_folder:        specBp("mutate", "Delete content browser folder(s) - counterpart to delete_asset, which leaves the parent directory entry behind as an orphan. Empty folders only by default; pass force=true to also delete any assets still inside (Content Browser 'Delete folder' equivalent). A World Partition map's __ExternalActors__ and __ExternalObjects__ packages for the folder go with it and are counted in externalPackagesDeleted; packages still loaded are kept and reported. Per-path status (deleted/absent/failed) with reason (invalid_path/protected_path/not_empty/delete_failed) and a sample of contained assets on not_empty entries.", "delete_folder"),
    set_mesh_nav:         specBp("mutate", "Set StaticMesh nav contribution (#167).", "set_mesh_nav"),
    create_user_defined_enum: specBp("mutate", "Create a UserDefinedEnum content asset, optionally pre-populated with values (#686).", "create_user_defined_enum"),
    list_enum_values:     specBp("read", "List a UEnum's enumerators (index, authored short name, display name, value). Works on native and UserDefinedEnum assets (#686).", "list_enum_values"),
    edit_user_defined_enum: specBp("mutate", "Author a UserDefinedEnum content asset. op=add_value appends an enumerator (authored name is auto-assigned; pass displayName - or name - to set the editable display text). op=rename_value sets a new displayName on the enumerator resolved by index or name (matches short or display name). op=remove_value deletes it. Recompiles dependents automatically. Native UEnums are not editable (#686).", "edit_user_defined_enum"),
    create_user_defined_struct: specBp("mutate", "Create a UserDefinedStruct content asset, optionally pre-populated with fields (#735).", "create_user_defined_struct"),
    list_struct_fields:   specBp("read", "List a UserDefinedStruct's members (index, internal name, friendly/display name, GUID, type label, and typeSpec, which add_field and set_field_type accept back). Use this to find the GUID for a stable rename/retype. Native structs are not editable (#735).", "list_struct_fields"),
    edit_user_defined_struct: specBp("mutate", "Author a UserDefinedStruct content asset. op=add_field appends a member (pass fieldName for its display name; type accepts scalars, structs, enums, object refs and containers such as struct:/Game/S.S[], TArray<int>, Set<Name>, Map<Name,int>, and a field typeSpec from list_struct_fields round-trips). op=rename_field sets a new newDisplayName on the member resolved by fieldGuid or fieldName - the member GUID is preserved so existing Blueprint pins and DataTable rows survive. op=set_field_type changes a member's type. op=remove_field deletes it. add_field, set_field_type and remove_field recompile every loaded Blueprint whose class holds the struct, reinstancing its live instances, and list them in dependentsRecompiled. Native structs are not editable (#735).", "edit_user_defined_struct"),
    rename_struct_field:  specBp("mutate", "Rename a UserDefinedStruct field's display name while preserving its member GUID, so Blueprint pins and DataTable rows keyed off it survive. The same edit as edit_user_defined_struct(op=rename_field). fieldName matches the friendly or internal name (#735).", "rename_struct_field"),
    // Per-asset exclusive locking for concurrent agents. The lock registry
    // lives in the bridge (the shared editor), keyed by asset path with a TTL
    // so a crashed session never wedges an asset. sessionId defaults to this
    // server process; pass it explicitly to coordinate across processes.
    lock: {
      kind: "handler",
      effect: "mutate",
      editorBound: "Calls the acquire_lock bridge method. The lock registry lives in the editor.",
      assetCoordination: true,
      rawBridgeMethods: { acquire_lock: "mutate" },
      params: {
        required: ["assetPath"],
        optional: ["ttlSeconds", "sessionId", "path"],
        notes: {
          ttlSeconds: "default 300",
        },
      },
      description: "Acquire an exclusive lock on an asset for this editor. Returns acquired=true, or acquired=false with holder{sessionId,ttlSecondsRemaining} when another session holds it.",
      handler: async (ctx, p) => ctx.bridge.call("acquire_lock", {
        path: p.assetPath ?? p.path,
        sessionId: lockOwner(ctx, p),
        ttlSeconds: p.ttlSeconds,
      }),
    },
    unlock: {
      kind: "handler",
      effect: "mutate",
      editorBound: "Calls the release_lock bridge method. The lock registry lives in the editor.",
      assetCoordination: true,
      rawBridgeMethods: { release_lock: "mutate" },
      params: { required: ["assetPath"], optional: ["force", "sessionId", "path"] },
      description: "Release an asset lock held by this editor (or force=true to break any holder's lock).",
      handler: async (ctx, p) => ctx.bridge.call("release_lock", {
        path: p.assetPath ?? p.path,
        sessionId: lockOwner(ctx, p),
        force: p.force,
      }),
    },
    list_locks:           { ...specBp("read", "List all currently-held asset locks with holder session id, acquiredAt, and ttlSecondsRemaining.", "list_locks"), assetCoordination: true },
    unlock_all: {
      kind: "handler",
      effect: "mutate",
      editorBound: "Calls the release_session_locks bridge method. The lock registry lives in the editor.",
      assetCoordination: true,
      rawBridgeMethods: { release_session_locks: "mutate" },
      params: { optional: ["sessionId"] },
      description: "Release every lock held by one session in a single call, returning the number released. Defaults to the addressed editor's own session; pass sessionId to clear a different one (for example after a crashed session left assets wedged).",
      handler: async (ctx, p) => ctx.bridge.call("release_session_locks", {
        sessionId: lockOwner(ctx, p),
      }),
    },
    diff:                 specBp("read", "Semantic structural diff between two assets, dispatching on the asset's class. Blueprints: parent class, variables, functions, components, per-graph node and connection deltas. Skeleton and SkeletalMesh: raw bone additions and removals, reparenting (bone, fromParent, toParent), raw-index changes (bone, fromIndex, toIndex), and declared virtual-bone additions and removals, with hierarchyCompatible and editorCompatible reported SEPARATELY. That separation is the point: it answers whether two skeletons are bone-compatible enough to register as Compatible Skeletons or whether a retarget is required, because appending bones (virtual ones especially) leaves the shared hierarchy intact while reparenting an existing bone does not (#879). Deliberately OUT of scope and reported as such: reference-pose transforms (referencePoseCompared=false), export names (exportNamesCompared=false), sockets and retarget sources; structureScope spells the boundary out in the result. Both paths must be the same class. Other asset types report that diffing is not supported yet rather than failing opaquely.", "diff_asset"),
    diagram: assetGraphDiagramAction,
    ...epicActions,
    // #2169: the engine tool can answer success while the section stays
    // unbound, so the binding is read back before the answer is believed.
    epic_assign_clothing_to_section: withBridgeFollowUp(
      epicActions.epic_assign_clothing_to_section,
      verifyEpicClothBinding,
      "The server reads the section back afterwards and answers cloth_bind_not_applied when it is not bound to the asset. bind_cloth_to_section is the native route, which also clears a stale LodMap entry.",
    ),
  },
  {
    ...epicSchema,
    // #1057: every key a spec'd handler declares, generated from its C++
    // registration. A key listed again below is shared with hand-written
    // actions, and tests/unit/handler-specs.test.ts holds the two to one type.
    ...specSchema,
    ...diagramSchema({ ...epicSchema, ...specSchema }),
    ...inlineSchema,
    // Spec'd keys whose zod refinements (bounds, integer, non-empty) the spec
    // types cannot carry. Each matches its spec's type, which
    // tests/unit/handler-specs.test.ts holds it to.
    nameRegex: z.string().max(512).refine((value) => {
      try { new RegExp(value); return true; } catch { return false; }
    }, "nameRegex must be a valid regular expression").optional().describe("Asset name regex; regexIgnoreCase defaults true"),
    width: z.number().int().min(1).max(8192).optional().describe("create_render_target_2d: pixel width, 1-8192 (default 512)"),
    height: z.number().int().min(1).max(8192).optional().describe("create_render_target_2d: pixel height, 1-8192 (default 512)"),
    targetGamma: z.number().min(0).optional().describe("create_render_target_2d: target gamma (default 0 uses engine behavior)"),
    elements: z.array(z.unknown()).min(1).optional().describe("append_array_elements: one or more values to append after full prevalidation. remove_array_elements: values to remove; every equal entry goes"),
    assetLodIndex: z.number().int().min(0).optional().describe("bind_cloth_to_section: which LOD inside the clothing asset to bind (default: lodIndex, clamped to the asset's LOD count) (#1139)"),
    sectionIndex: z.number().int().min(0).optional().describe("get_mesh_geometry / measure_mesh_geometry: restrict to one render section; omit for every section. bind_cloth_to_section / unbind_cloth_from_section: the render section (required). read_skeletal_mesh_weight_report / restrict_skeletal_mesh_influences: the render section whose source vertices to select; not with vertexIds"),
    uvChannel: z.number().int().min(0).optional().describe("get_mesh_geometry: which UV channel to return (default 0)"),
    assignments: z.array(z.object({
      assetPath: z.string().min(1),
      materialPath: z.string().min(1),
      slotName: z.string().optional(),
      slotIndex: z.number().int().optional(),
    })).min(1).max(500).optional().describe("set_mesh_materials_batch entries: [{assetPath, materialPath, slotName? | slotIndex?}] (max 500). slotName is preferred for imported kits because slot indices are not stable across reimports"),
    // Each renames[] item is exactly one of three shapes, so a key outside them is refused rather than stripped (#1291).
    renames: strictItems(specSchema.renames),
    // Three handlers share this key with three element shapes, and one key has
    // one type, so each element's fields are checked by its handler.
    items: z.array(z.record(z.string(), z.unknown())).min(1).max(500).optional().describe("Batch entries (max 500): import_texture_batch takes {filePath, packagePath?, name?, replaceExisting?, preset?, settings?}; bulk_set_properties takes {assetPath, properties}; bulk_upsert_data_assets takes {name, packagePath, className, properties?}"),
    expandDepth: z.number().int().min(0).max(5).optional().describe("read_properties / get_properties: inline owned subobjects to this depth, 0-5 (default 0) (#755)"),
    maxExpandedObjects: z.number().int().positive().optional().describe("read_properties / get_properties: cap on expanded objects (default 64) (#755)"),
    lodIndex: z.number().int().min(0).optional().describe("get_mesh_geometry / measure_mesh_geometry: which LOD to read (default 0). mesh_boolean: which LOD of each input mesh to read (default 0). skeletal and static mesh build-setting and skin-weight actions: which source LOD to target (default 0). UV actions: which LOD to act on (default 0). bind_cloth_to_section / unbind_cloth_from_section: the mesh LOD holding the section (required)"),
    vertexIndices: z.array(z.number().int().min(0)).min(1).max(256).optional().describe("read_skeletal_mesh_skin_weights: source MeshDescription vertex IDs to read (1-256)"),
    profileName: z.string().min(1).optional().describe("skeletal mesh skin-weight actions: existing skin-weight profile; omit or pass 'default' for the default profile"),
    // The influence entries have no field declaration a spec can carry, so the
    // handler checks them, before anything is written.
    edits: z.array(z.object({
      vertexIndex: z.number().int().min(0),
      influences: z.array(z.record(z.string(), z.unknown())).min(1).max(64),
    })).min(1).max(256).optional().describe("set_skeletal_mesh_skin_weights: selected source vertices and their complete replacement influences, each {boneName, weight? (0 to 1) | rawWeight? (1 to 65535)}"),
    // The IMC actions dispatch to gameplay handlers, so their keys come from
    // that spec. `key` is also the StringTable entry key, so it names both.
    ...borrowSchema(gameplaySpecSchema, ["mappingContext", "inputAction", "imcPath", "inputActionPath", "mappingIndex"]),
    key: z.string().optional().describe("Key name for add_input_mapping or StringTable entry key (e.g. 'Mouse2D', 'LeftMouseButton') (#525)"),
    // import_model. Its own paramSpec holds each call to these types, nanite (a
    // boolean there, a string for the mesh-edit actions) included.
    destination: z.string().optional().describe("import_model: content folder to import into, such as /Game/Generated/Models"),
    kind: z.string().optional().describe("import_model: auto (default) | static | skeletal"),
    place: z.boolean().optional().describe("import_model: spawn an actor for the imported mesh in the editor level (default false)"),
    location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("import_model: world location of the placed actor"),
    // Hand-written actions only: search, migrate and the locks.
    searchAll: z.boolean().optional().describe("Search all content roots (plugins, engine content) not just /Game/"),
    exportName: z.string().optional(),
    allowDirty: z.boolean().optional().describe("migrate: has no effect. The engine saves every unsaved package before migrating and prompts for each, so migrate refuses while any package is unsaved (#760)"),
    destinationContentDir: z.string().optional().describe("migrate: the TARGET project's Content folder (#760)"),
    includeDependencies: z.boolean().optional().describe("migrate: also copy referenced assets (default true) (#760)"),
    // lock / unlock / unlock_all all default this to the server process's own
    // session id; it is only passed explicitly to coordinate across processes.
    sessionId: z.string().optional().describe("lock / unlock / unlock_all: owning session id (defaults to this server process)"),
    ttlSeconds: z.number().optional().describe("lock: seconds before the lock auto-expires (default 300)"),
  }, { label: { text: "assets", description: "import/move/rename/delete content browser assets", keywords: ["datatable", "static mesh", "texture", "import"] } },
);
