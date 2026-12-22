import { readFileSync } from "node:fs";
import { crc32 } from "node:zlib";
import { describe, expect, it } from "vitest";
// @ts-expect-error plain Node script without types
import {
  HEADER_PAGE,
  buildCommands,
  casual,
  letters,
  packModels,
  readDictionary,
  withHeader,
} from "../../tools/offline-pack.mjs";

const dict = readDictionary(
  "tell T EH1 L\nme M IY1\na AH0\na(2) EY1\njoke JH OW1 K\nto T UW1 # common\n",
);

describe("offline-pack", () => {
  it("gives the same phonemes as Espressif's own example", () => {
    expect(buildCommands("joke|tell me a joke", dict)).toEqual([
      "joke|tell me a joke|TfL Mm c qbK",
    ]);
  });
  it("adds the reduced American variant", () => {
    expect(buildCommands("x|to me", dict)).toEqual(["x|to me|To Mm", "x|to me|Tc Mm"]);
    expect(buildCommands("x|to me\nx|to me|Tc Mm\nx|to me|Tm Mm", dict)).toEqual(["x|to me|To Mm", "x|to me|Tc Mm", "x|to me|Tm Mm"]);
    expect(() => buildCommands("x|to me|Tm Mm", dict)).toThrow();
  });
  it("flaps T like casual American speech, also across words", () => {
    expect(casual(["S EH1 T", "AH0"])).toEqual(["S EH1 D", "AH0"]);
    expect(casual(["L IH1 T AH0 L"])).toEqual(["L IH1 D AH0 L"]);
    expect(casual(["T W EH1 N T IY0"])).toEqual(["T W EH1 N IY0"]);
    expect(casual(["IH1 T", "AH1 P"])).toEqual(["IH1 D", "AH1 P"]);
    // Not before a stressed vowel, at the start of the phrase, after another consonant or at the very end.
    for (const w of ["AH0 T AE1 K", "T AH0", "S T AH0 P", "D EY1 T"])
      expect(casual([w])).toEqual([w]);
  });
  it("refuses unknown words, digits, duplicates and unknown phonemes", () => {
    for (const bad of ["x|tell him", "x|tell 5", "X|tell me", "x|tell me\ny|tell me", ""])
      expect(() => buildCommands(bad, dict)).toThrow();
    expect(() => letters("QQ1")).toThrow();
  });
  it("packs files 16-byte aligned behind a checked header", () => {
    const bin: Buffer = withHeader(
      packModels([
        {
          name: "mn7_en",
          files: [
            { name: "a", data: Buffer.from("hello") },
            { name: "b", data: Buffer.from("world") },
          ],
        },
      ]),
    );
    const body = bin.subarray(HEADER_PAGE);
    expect(bin.readUInt32LE(4)).toBe(body.length);
    expect(bin.readUInt32LE(8)).toBe(crc32(body) >>> 0);
    expect(body.length % 16).toBe(0);
    const at = body.readUInt32LE(4 + 36 + 40 + 32);
    expect(at % 16).toBe(0);
    expect(body.subarray(at, at + 5).toString()).toBe("world");
  });
  it("keeps the phrase file in the accepted format", () => {
    const words = readFileSync("firmware/offline/phrases.txt", "utf8")
      .split(/\r?\n/)
      .filter((l) => l && !l.startsWith("#"));
    for (const l of words) expect(l).toMatch(/^[a-z][a-z0-9_:]{0,22}\|[a-z' ]{1,62}(\|[A-Za-z][A-Za-z ]{0,61})?$/);
  });
});
