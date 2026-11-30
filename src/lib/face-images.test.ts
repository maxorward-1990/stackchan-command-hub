import { describe, expect, it } from "vitest";
import { FACE_KEYS, FACE_MAX_BASE64, normalizeFaces, sendFaces } from "./face-images";

const jpeg = (bytes: number) => btoa(String.fromCharCode(0xff, 0xd8, 0xff, 0xe0, ...new Array(bytes - 6).fill(7), 0xff, 0xd9));

describe("task 17 part 2 face images", () => {
  it("matches the firmware list, including sleep and angry", () => {
    expect(FACE_KEYS).toEqual(["neutral", "listening", "thinking", "looking", "speaking", "happy", "found", "angry", "error", "sleep"]);
    expect(FACE_MAX_BASE64).toBe(54612);
  });
  it("keeps only known emotions with bounded JPEG base64", () => {
    const ok = jpeg(30);
    expect(normalizeFaces({ happy: ok, sleep: ok, bogus: ok, angry: "iVBORw0KGgo=", error: 5 })).toEqual({ happy: ok, sleep: ok });
    expect(normalizeFaces({ happy: "/9j/" + "A".repeat(FACE_MAX_BASE64) })).toBeUndefined();
    expect(normalizeFaces(null)).toBeUndefined();
    expect(normalizeFaces({})).toBeUndefined();
  });
  it("uploads in ordered chunks with byte offsets and removes pictures the profile lacks", async () => {
    const big = jpeg(5000); // 6668 base64 chars -> 2 chunks
    const calls: { action?: string; emotion?: string; offset?: number; total?: number; data?: string }[] = [];
    const steps: number[] = [];
    const r = await sendFaces({ sleep: big, happy: jpeg(30) }, ["happy", "error", "unknown"], async (b) => { calls.push(b as (typeof calls)[number]); }, (d) => steps.push(d));
    expect(r).toEqual({ uploaded: 2, removed: 1 });
    expect(calls.map((c) => [c.action, c.emotion, c.offset])).toEqual([
      ["upload", "happy", 0], ["upload", "sleep", 0], ["upload", "sleep", 3072], ["delete", "error", undefined],
    ]);
    expect(calls[1]?.total).toBe(5000);
    expect(calls.slice(1, 3).map((c) => c.data).join("")).toBe(big);
    expect(steps).toEqual([1, 2, 3, 4]);
  });
});
