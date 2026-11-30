// @session independent: Per-user secret values plugins declare, kept in one owner-only file and delivered into this process's environment.
/**
 * The secret store a plugin's manifest opts into with `secrets:`
 * (docs/plugins-authoring.md, "Secrets").
 *
 *   secrets:
 *     - name: TRIPO_API_KEY       # an environment variable name
 *       label: Tripo API key
 *       url: https://...          # where the user gets one
 *
 * Plugin code reads and writes the values with `this.secrets` in a task. Each
 * value is kept per user in `<authDir>/plugin-secrets.json` (normally
 * ~/.ue-mcp), written owner-only like the registry and GitHub tokens beside
 * it. When the plugin loads, and on every `set`, the value is put into this
 * process's environment under its name, so a child process the plugin starts
 * (a vendor CLI) reads it with no restart. An environment variable the user
 * set themselves always wins and is never overwritten or removed.
 *
 * Core stores these values on a plugin's behalf and never uses one. Every
 * value it holds is registered with core/secret-values.ts, so log lines and
 * feedback bodies redact it; no route or result returns one.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { authDir } from "../github/auth.js";
import { writePrivateFile } from "../core/private-file.js";
import { addSecretValue, removeSecretValue } from "../core/secret-values.js";
import type { ManifestSecret } from "./manifest.js";

/** Where a secret's effective value comes from. */
export type SecretSource = "env" | "store";

/** What a plugin, or a view through it, may know about one secret: never its value. */
export interface PluginSecretStatus {
  name: string;
  label: string;
  url?: string;
  /** A value is available to the plugin. */
  set: boolean;
  /** `env` when the user's own environment variable holds it, `store` when ue-mcp does; null when unset. */
  source: SecretSource | null;
}

/** `this.secrets` in a plugin task: the plugin's declared secrets and nothing else. */
export interface PluginSecrets {
  /** The value the plugin should use: the user's environment variable, else the stored one. */
  get(name: string): string | undefined;
  /** Store a value for this user and deliver it into the environment. */
  set(name: string, value: string): Promise<void>;
  /** Remove the stored value, and take it back out of the environment if ue-mcp put it there. */
  clear(name: string): Promise<void>;
  /** Whether each declared secret (or the one named) is set, and from where. Never the value. */
  status(): PluginSecretStatus[];
  status(name: string): PluginSecretStatus;
  /** The names the manifest declares. */
  names(): string[];
}

interface StoreFile {
  version: 1;
  /** Package name to secret name to value. */
  plugins: Record<string, Record<string, string>>;
}

const MAX_VALUE_LENGTH = 8192;

export const secretsFile = (): string => path.join(authDir(), "plugin-secrets.json");

/** Values this process put into its environment, by variable name. */
const delivered = new Map<string, string>();
/** Every value held in memory, by package then name, so a clear can unregister it. */
const held = new Map<string, Map<string, string>>();
/** Writes run one at a time, each re-reading the file so another process's write is kept. */
let writeChain: Promise<void> = Promise.resolve();

function readStore(): StoreFile {
  try {
    const raw = JSON.parse(fs.readFileSync(secretsFile(), "utf-8")) as Partial<StoreFile>;
    if (raw && typeof raw.plugins === "object" && raw.plugins !== null) return { version: 1, plugins: raw.plugins };
  } catch {
    // Missing or unreadable: nothing stored.
  }
  return { version: 1, plugins: {} };
}

/** The user set this variable themselves: present, and not a value this process delivered. */
function heldByUserEnv(name: string): boolean {
  const v = process.env[name];
  return v !== undefined && v !== "" && delivered.get(name) !== v;
}

function deliver(name: string, value: string): void {
  if (heldByUserEnv(name)) return;
  process.env[name] = value;
  delivered.set(name, value);
}

function undeliver(name: string): void {
  const mine = delivered.get(name);
  if (mine === undefined) return;
  if (process.env[name] === mine) delete process.env[name];
  delivered.delete(name);
}

function hold(pkg: string, name: string, value: string | undefined): void {
  let m = held.get(pkg);
  if (!m) held.set(pkg, (m = new Map()));
  const old = m.get(name);
  if (old === value) return;
  if (old !== undefined) removeSecretValue(old);
  if (value === undefined) m.delete(name);
  else {
    m.set(name, value);
    addSecretValue(value);
  }
}

function update(mutate: (store: StoreFile) => void): Promise<void> {
  const next = writeChain.then(async () => {
    const store = readStore();
    mutate(store);
    await writePrivateFile(secretsFile(), JSON.stringify(store, null, 2));
  });
  // A failed write rejects its caller and does not wedge the ones after it.
  writeChain = next.catch(() => {});
  return next;
}

/**
 * Load one plugin's stored secrets at plugin load: each value is registered
 * for redaction and delivered into the environment unless the user's own
 * variable holds it. Returns the plugin's `this.secrets`.
 */
export function loadPluginSecrets(pkg: string, declared: readonly ManifestSecret[]): PluginSecrets {
  const stored = readStore().plugins[pkg] ?? {};
  for (const s of declared) {
    const value = stored[s.name];
    if (typeof value === "string" && value !== "") {
      hold(pkg, s.name, value);
      deliver(s.name, value);
    }
  }
  return pluginSecrets(pkg, declared);
}

/** The `this.secrets` accessor for one plugin, over its declared names only. */
export function pluginSecrets(pkg: string, declared: readonly ManifestSecret[]): PluginSecrets {
  const byName = new Map(declared.map((s) => [s.name, s]));
  const require = (name: string): ManifestSecret => {
    const s = byName.get(name);
    if (!s) {
      const names = [...byName.keys()];
      throw new Error(
        `${pkg} declares no secret '${name}'.` + (names.length ? ` It declares: ${names.join(", ")}.` : " Declare it under secrets: in ue-mcp.plugin.yml."),
      );
    }
    return s;
  };
  const statusOf = (s: ManifestSecret): PluginSecretStatus => {
    const fromEnv = heldByUserEnv(s.name);
    const fromStore = held.get(pkg)?.has(s.name) ?? false;
    return {
      name: s.name,
      label: s.label,
      ...(s.url ? { url: s.url } : {}),
      set: fromEnv || fromStore,
      source: fromEnv ? "env" : fromStore ? "store" : null,
    };
  };
  function status(): PluginSecretStatus[];
  function status(name: string): PluginSecretStatus;
  function status(name?: string): PluginSecretStatus | PluginSecretStatus[] {
    return name === undefined ? declared.map(statusOf) : statusOf(require(name));
  }
  return {
    get(name) {
      require(name);
      if (heldByUserEnv(name)) return process.env[name];
      return held.get(pkg)?.get(name);
    },
    async set(name, value) {
      require(name);
      if (typeof value !== "string") throw new Error(`a value for ${name} must be a string`);
      const v = value.trim();
      if (v === "") throw new Error(`a value for ${name} cannot be empty; clear it instead`);
      if (v.length > MAX_VALUE_LENGTH || /[\r\n\0]/.test(v)) throw new Error(`that is not a usable value for ${name}`);
      await update((store) => {
        store.plugins[pkg] = { ...(store.plugins[pkg] ?? {}), [name]: v };
      });
      hold(pkg, name, v);
      if (delivered.has(name) || !heldByUserEnv(name)) deliver(name, v);
    },
    async clear(name) {
      require(name);
      await update((store) => {
        const own = { ...(store.plugins[pkg] ?? {}) };
        delete own[name];
        if (Object.keys(own).length === 0) delete store.plugins[pkg];
        else store.plugins[pkg] = own;
      });
      hold(pkg, name, undefined);
      undeliver(name);
    },
    status,
    names: () => [...byName.keys()],
  };
}

/** For tests: forget what this process delivered and holds, restoring the environment. */
export function resetPluginSecretsForTests(): void {
  for (const name of [...delivered.keys()]) undeliver(name);
  for (const [, m] of held) for (const v of m.values()) removeSecretValue(v);
  held.clear();
}
