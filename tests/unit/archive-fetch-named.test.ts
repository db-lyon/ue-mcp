/**
 * A download that cannot reach its host says which URL and why (#2074).
 * Node reports every network failure as the bare "fetch failed", which is all
 * an install printed, so a failure in CI could not be told from any other.
 * A GET whose reused connection the server closed unanswered is sent again.
 */
import * as http from "node:http";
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

/**
 * A server that closes the connection of its first `drops` requests without
 * answering, the way a server's keep-alive timeout closes a reused connection
 * the moment a request arrives on it, and answers the rest.
 */
async function dropping(drops: number): Promise<{ origin: string; seen: string[]; stop: () => Promise<void> }> {
  const seen: string[] = [];
  const server = http.createServer((req, res) => {
    seen.push(`${req.method} ${req.url}`);
    if (seen.length <= drops) {
      req.socket.destroy();
      return;
    }
    res.end("zip");
  });
  await new Promise<void>((resolve) => server.listen(0, "127.0.0.1", () => resolve()));
  return {
    origin: `http://127.0.0.1:${(server.address() as net.AddressInfo).port}`,
    seen,
    stop: async () => {
      server.closeAllConnections();
      await new Promise<void>((resolve) => server.close(() => resolve()));
    },
  };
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

  it("sends a GET again when its connection closes before any response, as a timed-out keep-alive does", async () => {
    const server = await dropping(1);
    try {
      const res = await fetchNamed(`${server.origin}/ext.zip`);
      expect(await res.text()).toBe("zip");
      expect(server.seen).toEqual(["GET /ext.zip", "GET /ext.zip"]);
    } finally {
      await server.stop();
    }
  });

  it("sends it once more only, then names the URL and the socket's reason", async () => {
    const server = await dropping(Infinity);
    try {
      const url = `${server.origin}/p.zip`;
      const error = await fetchNamed(url).then(() => null, (e: unknown) => e as Error);
      expect(error?.message).toMatch(new RegExp(`^fetch failed: ${url.replace(/[.]/g, "\\.")} \\((UND_ERR_SOCKET|ECONNRESET)`));
      expect(server.seen).toEqual(["GET /p.zip", "GET /p.zip"]);
    } finally {
      await server.stop();
    }
  });

  it("does not repeat a POST", async () => {
    const server = await dropping(Infinity);
    try {
      await expect(fetchNamed(`${server.origin}/report`, { method: "POST", body: "x" })).rejects.toThrow(/fetch failed/);
      expect(server.seen).toEqual(["POST /report"]);
    } finally {
      await server.stop();
    }
  });

  it("leaves an abort as the abort it is", async () => {
    const url = `http://127.0.0.1:${await closedPort()}/x`;
    const error = await fetchNamed(url, { signal: AbortSignal.abort() }).then(() => null, (e: unknown) => e as Error);
    expect(error?.name).toBe("AbortError");
  });
});
