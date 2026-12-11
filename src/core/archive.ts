// @session independent: Downloads, verifies and unpacks the zip it is handed. Pure plumbing over its arguments.
/**
 * Fetching and unpacking the zips ue-mcp installs: extensions, bridge
 * binaries and editor plugins. A download is checked against its SHA-256
 * before anything reads it.
 */
import * as crypto from "node:crypto";
import * as fs from "node:fs";
import * as path from "node:path";
import { execFileSync } from "node:child_process";

export function sha256Of(file: string): string {
  return crypto.createHash("sha256").update(fs.readFileSync(file)).digest("hex");
}

/**
 * `fetch`, with a network failure that names the URL and what the socket
 * said. Node reports every one of them as the bare "fetch failed" and keeps
 * the reason (ECONNREFUSED, ECONNRESET, a timeout) on `cause`, so an install
 * that printed only the message left nobody able to tell which request
 * failed or why.
 *
 * A GET whose connection is closed before any response comes back is sent
 * once more, on a new connection. fetch reuses an idle keep-alive connection,
 * and a server that times that connection out as the request goes up closes
 * it with the request unanswered: undici reports "other side closed" on Linux
 * and ECONNRESET on Windows (#2074). The long synchronous project setup
 * between reading a manifest and downloading its zip from the same host makes
 * that likely. Browsers retry the same way; a GET is safe to repeat.
 */
export async function fetchNamed(url: string, init?: RequestInit): Promise<Response> {
  const method = (init?.method ?? "GET").toUpperCase();
  const retryable = method === "GET" || method === "HEAD";
  for (let attempt = 1; ; attempt++) {
    try {
      return await fetch(url, init);
    } catch (e) {
      if (attempt === 1 && retryable && closedBeforeResponse(e) && !init?.signal?.aborted) continue;
      throw named(e, url);
    }
  }
}

/** Socket failures that mean the connection went away before the server answered. */
const CLOSED_BEFORE_RESPONSE = new Set(["UND_ERR_SOCKET", "UND_ERR_CLOSED", "ECONNRESET", "EPIPE"]);

function closedBeforeResponse(e: unknown): boolean {
  if (!(e instanceof Error) || e.name === "AbortError" || e.name === "TimeoutError") return false;
  const code = (e.cause as { code?: unknown } | undefined)?.code;
  return typeof code === "string" && CLOSED_BEFORE_RESPONSE.has(code);
}

/** The error to throw for `e`: a network failure gains the URL and the socket's reason; an abort stays as it is. */
function named(e: unknown, url: string): unknown {
  if (!(e instanceof Error) || e.name === "AbortError" || e.name === "TimeoutError") return e;
  const cause = e.cause as { code?: unknown; message?: unknown } | undefined;
  const why = [cause?.code, cause?.message].filter((v): v is string => typeof v === "string" && v.length > 0);
  return new Error(`${e.message}: ${url}${why.length > 0 ? ` (${[...new Set(why)].join(": ")})` : ""}`, { cause: e });
}

/** Download `url` to `dest` and refuse it unless it hashes to `sha256`. */
export async function downloadVerified(url: string, dest: string, sha256: string): Promise<void> {
  const res = await fetchNamed(url);
  if (!res.ok) throw new Error(`download failed (${res.status} ${res.statusText}): ${url}`);
  fs.writeFileSync(dest, Buffer.from(await res.arrayBuffer()));
  const actual = sha256Of(dest);
  if (actual !== sha256.toLowerCase()) {
    throw new Error(`${url} does not match the expected SHA-256 (expected ${sha256}, got ${actual})`);
  }
}

/**
 * bsdtar reads zip and ships with Windows 10+ and macOS. On Windows it is named
 * by path, because a Git Bash PATH puts GNU tar first and GNU tar cannot.
 */
export function extractZip(zip: string, into: string): void {
  fs.mkdirSync(into, { recursive: true });
  const tar = process.platform === "win32"
    ? path.join(process.env.SystemRoot ?? process.env.SYSTEMROOT ?? "C:\\Windows", "System32", "tar.exe")
    : "tar";
  try {
    execFileSync(tar, ["-xf", zip, "-C", into], { windowsHide: true, stdio: ["ignore", "ignore", "pipe"] });
  } catch {
    execFileSync("unzip", ["-q", "-o", zip, "-d", into], { windowsHide: true, stdio: ["ignore", "ignore", "pipe"] });
  }
}
