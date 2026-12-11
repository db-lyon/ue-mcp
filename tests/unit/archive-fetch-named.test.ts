/**
 * A download that cannot reach its host says which URL and why (#2074).
 * Node reports every network failure as the bare "fetch failed", which is all
 * an install printed, so a failure in CI could not be told from any other.
 */
import * as net from "node:net";
import { describe, expect, it } from "vitest";
import { downloadVerified, fetchNamed } from "../../src/core/archive.js";

/** A loopback port nothing listens on: bound, read, then released. */
async function closedPort(): Promise<number> {
  const server = net.createServer();
  await new Promise<void>((resolve) => server.listen(0, "127.0.0.1", () => resolve()));
  const port = (server.address() as net.AddressInfo).port;
  await new Promise<void>((resolve) => server.close(() => resolve()));
  return port;
}

describe("fetchNamed", () => {
  it("names the URL and the socket's reason when the host cannot be reached", async () => {
    const url = `http://127.0.0.1:${await closedPort()}/ext.zip`;
    const error = await fetchNamed(url).then(() => null, (e: unknown) => e as Error);
    expect(error?.message).toContain(url);
    expect(error?.message).toMatch(/^fetch failed: .*\(ECONNREFUSED/);
  });

  it("carries the same message through a verified download", async () => {
    const url = `http://127.0.0.1:${await closedPort()}/p.zip`;
    await expect(downloadVerified(url, "unused", "0".repeat(64))).rejects.toThrow(url);
  });

  it("leaves an abort as the abort it is", async () => {
    const url = `http://127.0.0.1:${await closedPort()}/x`;
    const error = await fetchNamed(url, { signal: AbortSignal.abort() }).then(() => null, (e: unknown) => e as Error);
    expect(error?.name).toBe("AbortError");
  });
});
