import { describe, expect, it } from "vitest";
import { readFileSync } from "node:fs";
// @ts-expect-error plain ESM tool without types
import { addRelease, alreadyReleased } from "../../tools/release-firmware.mjs";

const source = readFileSync("src/lib/firmware-releases.ts", "utf8");
const build = {
  version: "custom-v999",
  commit: "abcdef1234567",
  size: 3_000_000,
  md5: "0123456789abcdef0123456789abcdef",
  address: "0x10000",
};

describe("release-firmware", () => {
  it("adds an experimental entry with the recommendation's parts", () => {
    const { id, source: out } = addRelease(source, build, ["Test"], false, "2026-11-27");
    expect(id).toBe("v999");
    const entry = out.slice(
      out.indexOf('{ id: "v999",'),
      out.indexOf("] },", out.indexOf('{ id: "v999",')),
    );
    expect(entry).toContain("experimental: true");
    expect(entry).toContain("address: 0xc10000");
    expect(entry).toContain("Byggd av GitHub från commit abcdef1");
    expect(out).toMatch(/export const RECOMMENDED_ID = "v\d+";/);
    expect(out).not.toContain(`RECOMMENDED_ID = "v999"`);
  });
  it("moves the recommendation with --recommend", () => {
    const { source: out } = addRelease(source, build, [], true, "2026-11-27");
    expect(out).toContain('export const RECOMMENDED_ID = "v999";');
    expect(out).not.toContain('{ id: "v999", experimental');
  });
  it("promotes an already released experimental image when asked to recommend it", () => {
    const exp = addRelease(source, build, [], false, "2026-11-30").source;
    expect(alreadyReleased(exp, build.md5, false)).toBe(true);
    expect(alreadyReleased(exp, build.md5, true)).toBe(false);
    expect(alreadyReleased(exp, "f".repeat(32), false)).toBe(false);
    const rec = addRelease(exp, build, ["Rekommenderad"], true, "2026-11-30").source;
    expect(rec).toContain('export const RECOMMENDED_ID = "v999";');
    expect(rec.split('{ id: "v999",').length - 1).toBe(1);
    expect(rec).not.toContain('{ id: "v999", experimental');
    expect(alreadyReleased(rec, build.md5, true)).toBe(true);
  });
  it("refuses duplicates, wrong addresses and bad checksums", () => {
    expect(() => addRelease(source, { ...build, version: "custom-v80" }, [], false, "x")).toThrow();
    expect(() => addRelease(source, { ...build, address: "0x0" }, [], false, "x")).toThrow();
    expect(() => addRelease(source, { ...build, md5: "nope" }, [], false, "x")).toThrow();
  });
  it("replaces an experimental entry of the same version with the newer preview build", () => {
    const first = addRelease(source, { ...build, version: "custom-v99", md5: "a".repeat(32), commit: "1111111aaa" }, [], false, "2026-11-29").source;
    const second = addRelease(first, { ...build, version: "custom-v99", md5: "b".repeat(32), commit: "2222222bbb" }, [], false, "2026-11-29").source;
    expect(second.split('{ id: "v99",').length - 1).toBe(1);
    expect(second).toContain("b".repeat(32));
    expect(second).not.toContain("a".repeat(32));
    expect(second).toContain("commit 2222222");
    // The recommended version is never replaced.
    const recId = /RECOMMENDED_ID = "(v\d+)"/.exec(source)![1];
    expect(() => addRelease(source, { ...build, version: `custom-${recId}` }, [], false, "x")).toThrow();
  });
});
