/** npm-style version ranges for plugin pins (`plugins: [{ version: "^0.2.0" }]`). */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { isValidRange, satisfiesRange } from "../../src/core/semver.js";
import { resolvePackage } from "../../src/extensions/resolver.js";

const yes = (version: string, range: string): void => expect(satisfiesRange(version, range), `${version} in ${range}`).toBe(true);
const no = (version: string, range: string): void => expect(satisfiesRange(version, range), `${version} not in ${range}`).toBe(false);

describe("satisfiesRange", () => {
  it("matches an exact version and nothing else", () => {
    yes("1.2.3", "1.2.3");
    yes("1.2.3", "=1.2.3");
    no("1.2.4", "1.2.3");
  });

  it("holds a caret below the next breaking version", () => {
    yes("0.2.5", "^0.2.0");
    no("0.3.0", "^0.2.0");
    no("0.1.9", "^0.2.0");
    yes("1.9.0", "^1.2.3");
    no("2.0.0", "^1.2.3");
    yes("0.0.3", "^0.0.3");
    no("0.0.4", "^0.0.3");
    yes("1.4.0", "^1.2");
    yes("0.9.9", "^0");
  });

  it("holds a tilde below the next minor", () => {
    yes("1.2.9", "~1.2.3");
    no("1.3.0", "~1.2.3");
    no("1.2.2", "~1.2.3");
    yes("1.9.0", "~1");
  });

  it("compares with >=, >, <=, < and partial versions", () => {
    yes("1.2.0", ">=1.2.0");
    no("1.1.9", ">=1.2");
    yes("1.3.0", ">1.2");
    no("1.2.9", ">1.2");
    yes("1.2.9", "<=1.2");
    no("1.3.0", "<=1.2");
    no("1.2.0", "<1.2");
    yes("1.2.5", "1.2");
    yes("1.2.5", "1.2.x");
    yes("7.0.0", "*");
    yes("7.0.0", "x");
  });

  it("ANDs comparators separated by spaces and ORs sets separated by ||", () => {
    yes("0.3.1", ">=0.2.0 <0.4.0");
    no("0.4.0", ">=0.2.0 <0.4.0");
    yes("0.3.1", ">= 0.2.0 < 0.4.0");
    yes("2.1.0", "^1.0.0 || ^2.0.0");
    no("3.0.0", "^1.0.0 || ^2.0.0");
  });

  it("lets a prerelease in only through a comparator on the same version", () => {
    yes("1.2.3-beta.4", "^1.2.3-beta.1");
    no("1.2.3-beta.0", "^1.2.3-beta.1");
    no("1.3.0-beta.1", "^1.2.3-beta.1");
    yes("1.3.0", "^1.2.3-beta.1");
    no("1.5.0-rc.1", "^1.2.3");
    no("2.0.0-beta.1", "^1.2.3");
    no("1.0.0-beta", "*");
  });

  it("never matches an unparseable version or range", () => {
    no("latest", "^1.0.0");
    no("1.0.0", "latest");
    expect(isValidRange("latest")).toBe(false);
    expect(isValidRange(">=0.2.0 <0.4.0")).toBe(true);
  });
});

describe("resolvePackage with a range pin", () => {
  let dir: string | undefined;
  afterEach(() => {
    if (dir) fs.rmSync(dir, { recursive: true, force: true });
    dir = undefined;
  });

  function install(version: string): string {
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-resolver-"));
    const pkg = path.join(dir, "node_modules", "ue-mcp-example");
    fs.mkdirSync(pkg, { recursive: true });
    fs.writeFileSync(path.join(pkg, "package.json"), JSON.stringify({ name: "ue-mcp-example", version }));
    return dir;
  }

  it("loads an installed version a caret pin allows", () => {
    expect(resolvePackage("ue-mcp-example", "^0.2.0", install("0.2.5")).version).toBe("0.2.5");
  });

  it("refuses one outside the range, saying range", () => {
    expect(() => resolvePackage("ue-mcp-example", "^0.2.0", install("0.3.0"))).toThrow(/asks for range \^0\.2\.0, installed 0\.3\.0/);
  });

  it("refuses a pin that is not a range", () => {
    expect(() => resolvePackage("ue-mcp-example", "newest", install("0.3.0"))).toThrow(/not a version range/);
  });
});
