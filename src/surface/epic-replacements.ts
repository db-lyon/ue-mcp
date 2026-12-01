// @session independent: A reviewed table of what to call instead of a wrapped engine tool an engine dropped.
/**
 * What to call instead of a wrapped Epic tool on the engines that no longer
 * carry it, for the cases the catalog cannot pair on its own (#2171).
 *
 * A tool an engine renamed within one toolset family becomes a successor of
 * the old action automatically (scripts/generate-epic-actions.mjs) and the
 * call is routed. One whose replacement takes different arguments cannot be
 * routed that way, so its unsupported_engine_version refusal names the route
 * instead. Keyed by the wrapped tool's qualified name; hand-edited.
 */
export const EPIC_TOOL_REPLACEMENTS: Readonly<Record<string, string>> = {
  // UE 5.9 replaced the batch save with EditorToolset.AssetToolset.SaveAsset, which takes one asset.
  "editor_toolset.toolsets.asset.AssetTools.save_assets":
    "Use asset(save) with assetPaths, which saves several packages on every engine and checks each save, or asset(epic_save_asset) with assetPath for one asset.",
};
