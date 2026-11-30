// @session independent: Type declarations of a plugin's secret store, as its task code sees it. No runtime code.
/**
 * The shape of `this.secrets` in a plugin task. Declared down here so the
 * task-authoring surface (flow/task.ts) can name it; the store itself is
 * extensions/plugin-secrets.ts.
 */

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
