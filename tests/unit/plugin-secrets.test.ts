/**
 * The per-user plugin secret store: owner-only file under the auth dir,
 * delivery into this process's environment at load and on set, the user's own
 * variable winning, and every held value redacted from logs and feedback.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { loadPluginSecrets, resetPluginSecretsForTests, secretsFile } from "../../src/extensions/plugin-secrets.js";
import { redactCredentials } from "../../src/core/redact-credentials.js";
import { scrubSecrets } from "../../src/feedback/secret-scrub.js";
import { clearSecretValues } from "../../src/core/secret-values.js";

const DECLARED = [{ name: "UE_MCP_TEST_DEMO_KEY", label: "Demo key", url: "https://demo.example/keys" }];
const NAME = DECLARED[0].name;
const VALUE = "dk-7f3a9c1e5b2d8f40";

let dir: string;
const saved = { authDir: process.env.UE_MCP_AUTH_DIR, key: process.env[NAME] };

beforeEach(() => {
  dir = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-secrets-"));
  process.env.UE_MCP_AUTH_DIR = dir;
  delete process.env[NAME];
});

afterEach(() => {
  resetPluginSecretsForTests();
  clearSecretValues();
  if (saved.authDir === undefined) delete process.env.UE_MCP_AUTH_DIR;
  else process.env.UE_MCP_AUTH_DIR = saved.authDir;
  if (saved.key === undefined) delete process.env[NAME];
  else process.env[NAME] = saved.key;
  fs.rmSync(dir, { recursive: true, force: true });
});

describe("plugin secret store", () => {
  it("stores a value owner-only, delivers it into the environment, and clears both", async () => {
    const secrets = loadPluginSecrets("ue-mcp-demo", DECLARED);
    expect(secrets.status()).toEqual([{ name: NAME, label: "Demo key", url: "https://demo.example/keys", set: false, source: null }]);

    await secrets.set(NAME, `  ${VALUE} `);
    expect(process.env[NAME]).toBe(VALUE);
    expect(secrets.get(NAME)).toBe(VALUE);
    expect(secrets.status(NAME)).toMatchObject({ set: true, source: "store" });
    expect(JSON.stringify(secrets.status())).not.toContain(VALUE);

    const file = secretsFile();
    expect(file).toBe(path.join(dir, "plugin-secrets.json"));
    expect(JSON.parse(fs.readFileSync(file, "utf8"))).toEqual({ version: 1, plugins: { "ue-mcp-demo": { [NAME]: VALUE } } });
    if (process.platform !== "win32") expect(fs.statSync(file).mode & 0o777).toBe(0o600);

    await secrets.clear(NAME);
    expect(process.env[NAME]).toBeUndefined();
    expect(secrets.get(NAME)).toBeUndefined();
    expect(JSON.parse(fs.readFileSync(file, "utf8")).plugins).toEqual({});
  });

  it("delivers a stored value when the plugin loads", async () => {
    fs.writeFileSync(path.join(dir, "plugin-secrets.json"), JSON.stringify({ version: 1, plugins: { "ue-mcp-demo": { [NAME]: VALUE } } }));
    const secrets = loadPluginSecrets("ue-mcp-demo", DECLARED);
    expect(process.env[NAME]).toBe(VALUE);
    expect(secrets.status(NAME)).toMatchObject({ set: true, source: "store" });
  });

  it("never overwrites or removes the user's own environment variable, which wins", async () => {
    process.env[NAME] = "from-the-user-env";
    const secrets = loadPluginSecrets("ue-mcp-demo", DECLARED);
    expect(secrets.status(NAME)).toMatchObject({ set: true, source: "env" });
    await secrets.set(NAME, VALUE);
    expect(process.env[NAME]).toBe("from-the-user-env");
    expect(secrets.get(NAME)).toBe("from-the-user-env");
    await secrets.clear(NAME);
    expect(process.env[NAME]).toBe("from-the-user-env");
  });

  it("refuses a name the manifest does not declare, and an empty value", async () => {
    const secrets = loadPluginSecrets("ue-mcp-demo", DECLARED);
    expect(() => secrets.get("OTHER_KEY")).toThrow(/declares no secret 'OTHER_KEY'/);
    await expect(secrets.set("OTHER_KEY", "x")).rejects.toThrow(/declares no secret/);
    await expect(secrets.set(NAME, "   ")).rejects.toThrow(/cannot be empty/);
    expect(fs.existsSync(path.join(dir, "plugin-secrets.json"))).toBe(false);
  });

  it("keeps another plugin's values when one plugin writes", async () => {
    fs.writeFileSync(path.join(dir, "plugin-secrets.json"), JSON.stringify({ version: 1, plugins: { "ue-mcp-other": { OTHER: "x" } } }));
    await loadPluginSecrets("ue-mcp-demo", DECLARED).set(NAME, VALUE);
    expect(JSON.parse(fs.readFileSync(path.join(dir, "plugin-secrets.json"), "utf8")).plugins).toEqual({
      "ue-mcp-other": { OTHER: "x" },
      "ue-mcp-demo": { [NAME]: VALUE },
    });
  });

  it("redacts every held value from log lines and feedback bodies, whatever its shape", async () => {
    await loadPluginSecrets("ue-mcp-demo", DECLARED).set(NAME, VALUE);
    expect(redactCredentials(`spawned with ${VALUE} in argv`)).toBe("spawned with [REDACTED] in argv");
    const scrubbed = scrubSecrets(`the key was ${VALUE}.`);
    expect(scrubbed.text).toBe("the key was [REDACTED].");
    expect(scrubbed.hits).toContainEqual({ rule: "plugin-secret", count: 1 });
  });
});
