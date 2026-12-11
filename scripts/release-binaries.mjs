/**
 * The publish gate for prebuilt bridge binaries: a release must carry a bridge
 * zip for every engine it promises and the SHA-256 manifest the installer
 * checks, or every binary install's update fails with "no prebuilt bridge".
 *
 *   gh release view vX.Y.Z --json assets --jq '.assets[].name' \
 *     | node scripts/release-binaries.mjs --version X.Y.Z [--manifest <manifest.json>]
 *
 * Reads the draft's asset names, one per line, on stdin. `--manifest` names the
 * release's own manifest, whose engines are the build set; each asset's engine
 * BuildId is printed, with a warning for one that records none. Exits 1 naming
 * each missing file and how to build and attach them.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { pathToFileURL } from "node:url";

/**
 * Every engine a release can ship a Win64 bridge for. `always` is required on
 * every release; `when-built` only once the binaries build includes it.
 *
 * `minBuildId` is the BuildId of the engine's .0 release. A preview's is lower,
 * and the installer refuses a zip whose BuildId is not the user's engine's
 * (#2072), so a zip built on a preview installs nowhere once users update.
 * Hotfixes keep the .0 BuildId, which makes a floor the right test.
 */
export const ENGINES = [
  { version: "5.7", required: "always", minBuildId: 47537391 },
  { version: "5.8", required: "always", minBuildId: 55116800 },
  { version: "5.9", required: "when-built", minBuildId: 61469031 },
];
export const PLATFORM = "Win64";

/** The engines every release must carry, whatever was built. */
export const REQUIRED_ENGINES = ENGINES.filter((e) => e.required === "always").map((e) => e.version);

/** The engines a release must carry when `built` is the binaries build set. */
export function requiredEngines(built = []) {
  const have = new Set(built);
  return ENGINES.filter((e) => e.required === "always" || have.has(e.version)).map((e) => e.version);
}

/** The engine versions a manifest's assets were built for. */
export function manifestEngines(manifest, platform = PLATFORM) {
  return (manifest?.assets ?? []).map((a) => zipEngine(a.file, platform)).filter(Boolean);
}

/** The BuildId a module manifest (`UnrealEditor.modules`) names, or null when it cannot be read. */
export function modulesBuildId(file) {
  try {
    const parsed = JSON.parse(fs.readFileSync(file, "utf8").replace(/^﻿/, ""));
    return typeof parsed.BuildId === "string" && parsed.BuildId.length > 0 ? parsed.BuildId : null;
  } catch {
    return null;
  }
}

/**
 * Why `buildId` cannot ship for engine `version`, or null when it can: below the
 * engine's .0 release (a preview), or not a launcher changelist at all. An engine
 * the table does not name has no floor.
 */
export function buildIdProblem(version, buildId) {
  const floor = ENGINES.find((e) => e.version === version)?.minBuildId;
  if (!floor) return null;
  if (!/^\d+$/.test(String(buildId ?? ""))) {
    return `UE ${version}: engine BuildId ${buildId ?? "unknown"} is not a launcher release; build the release binaries on the launcher's UE ${version}`;
  }
  if (Number(buildId) < floor) {
    return `UE ${version}: engine BuildId ${buildId} is older than the ${version}.0 release (${floor}), so it is a preview; update UE ${version} in the Epic Games Launcher before building release binaries`;
  }
  return null;
}

/** The engine's Fab plugin folder, found where UE_MCP_Bridge.Build.cs looks for it, or null. */
export function fabPluginDir(engineRoot) {
  const plugins = path.join(engineRoot, "Engine", "Plugins");
  const marketplace = path.join(plugins, "Marketplace");
  const candidates = [path.join(plugins, "Fab")];
  if (fs.existsSync(marketplace)) {
    candidates.push(...fs.readdirSync(marketplace).map((d) => path.join(marketplace, d)));
  }
  return candidates.find((dir) =>
    fs.existsSync(path.join(dir, "Fab.uplugin"))
    && fs.existsSync(path.join(dir, "Source", "Fab", "Public", "Importers", "GenericAssetImporter.h"))) ?? null;
}

/**
 * Why the binaries build must not use this engine for a release, as messages; empty when it can.
 * Its BuildId must be at least the .0 release's. Its Fab plugin must be there, or the bridge
 * compiles Fab's import and cache features out (#1894), and built for the same engine build, or
 * the editor refuses to load it beside the bridge.
 */
export function engineProblems(engineRoot, version, platform = PLATFORM) {
  const problems = [];
  const engineId = modulesBuildId(path.join(engineRoot, "Engine", "Binaries", platform, "UnrealEditor.modules"));
  const idProblem = buildIdProblem(version, engineId);
  if (idProblem) problems.push(idProblem);
  const fab = fabPluginDir(engineRoot);
  if (!fab) {
    problems.push(`UE ${version}: the Fab plugin is not installed, so the bridge would compile its Fab features out; install it from the Epic Games Launcher (Fab > Fab UE Plugin > Install to Engine) for UE ${version}`);
  } else {
    const fabId = modulesBuildId(path.join(fab, "Binaries", platform, "UnrealEditor.modules"));
    if (fabId !== engineId) {
      problems.push(`UE ${version}: the Fab plugin was built for engine BuildId ${fabId ?? "unknown"} and the engine is ${engineId ?? "unknown"}; update UE ${version} and the Fab UE Plugin in the Epic Games Launcher so they match`);
    }
  }
  return problems;
}

/** The engine version a bridge zip's file name says it is for, or null. */
export function zipEngine(file, platform = PLATFORM) {
  return new RegExp(`-UE(\\d+\\.\\d+)-${platform}\\.zip$`).exec(file ?? "")?.[1] ?? null;
}

/**
 * Each asset's engine BuildId by file name. The installer compares it with the
 * user's engine (#2072); a manifest from before that has none, and still installs.
 */
export function manifestBuildIds(manifest) {
  return Object.fromEntries((manifest?.assets ?? []).map((a) => [a.file, typeof a.buildId === "string" && a.buildId ? a.buildId : null]));
}

/** The files a release for `version` must carry. */
export function requiredBinaries(version, engines = REQUIRED_ENGINES, platform = PLATFORM) {
  return [
    ...engines.map((e) => `UE_MCP_Bridge-${version}-UE${e}-${platform}.zip`),
    `UE_MCP_Bridge-${version}-manifest.json`,
  ];
}

/** The required files not among `assets`. */
export function missingBinaries(version, assets, engines = REQUIRED_ENGINES, platform = PLATFORM) {
  const have = new Set(assets.map((a) => a.trim()).filter(Boolean));
  return requiredBinaries(version, engines, platform).filter((f) => !have.has(f));
}

/** The failure text for a release missing `missing`. */
export function missingMessage(version, missing) {
  return [
    `Release v${version} does not carry its prebuilt bridge binaries. Missing: ${missing.join(", ")}.`,
    "Build and attach them to the draft before bumping the version:",
    "  npm run binaries:build",
    "  npm run binaries:upload",
  ].join("\n");
}

function main() {
  const arg = (name) => {
    const i = process.argv.indexOf(name);
    return i >= 0 ? process.argv[i + 1] : null;
  };
  const version = arg("--version");
  if (!version) {
    console.error("::error::usage: node scripts/release-binaries.mjs --version X.Y.Z [--manifest file] < asset-names");
    process.exit(1);
  }
  const manifestFile = arg("--manifest");
  const manifest = manifestFile && fs.existsSync(manifestFile) ? JSON.parse(fs.readFileSync(manifestFile, "utf8")) : null;
  const built = manifestEngines(manifest);
  const buildIds = Object.entries(manifestBuildIds(manifest));
  for (const [file, id] of buildIds) console.log(`${file}: engine BuildId ${id ?? "not recorded"}`);
  const unrecorded = buildIds.filter(([, id]) => !id).map(([file]) => file);
  if (unrecorded.length) {
    console.warn(`::warning::${unrecorded.join(", ")} record no engine BuildId, so the manifest does not say which engine build each is for; rebuild them with npm run binaries:build`);
  }
  const tooOld = buildIds
    .filter(([, id]) => id)
    .map(([file, id]) => buildIdProblem(zipEngine(file), id))
    .filter(Boolean);
  if (tooOld.length) {
    for (const p of tooOld) console.error(`::error::${p}`);
    process.exit(1);
  }
  const engines = requiredEngines(built);
  const assets = fs.readFileSync(0, "utf8").split(/\r?\n/);
  const missing = missingBinaries(version, assets, engines);
  if (missing.length) {
    console.error(`::error::${missingMessage(version, missing).split("\n").join("%0A")}`);
    console.error(missingMessage(version, missing));
    process.exit(1);
  }
  console.log(`Release v${version} carries ${requiredBinaries(version, engines).join(", ")}.`);
}

const invokedAsScript = process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href;
if (invokedAsScript) main();
