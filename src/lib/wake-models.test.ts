import { describe, expect, it } from "vitest";
import { manifestProblem, pairWakeFiles, uploadWakeModel, wakeModelName } from "./wake-models";

const tflite = (n: number) => { const b = new Uint8Array(n); b.set([0, 0, 0, 0, 0x54, 0x46, 0x4c, 0x33]); return b; };
const manifest = (micro: Record<string, unknown> = {}) => new TextEncoder().encode(JSON.stringify({
  type: "micro", wake_word: "Hej din horunge", micro: { probability_cutoff: 0.97, sliding_window_size: 5, tensor_arena_size: 22860, feature_step_size: 10, ...micro },
}));

describe("task 28 wake models", () => {
  it("turns file names into names the robot accepts", () => {
    expect(wakeModelName("Hej_Din-Horunge.tflite")).toBe("hej_din_horunge");
    expect(wakeModelName("C:/x/Hallå Över.json")).toBe("halla_over");
    expect(wakeModelName("a".repeat(40) + ".tflite")).toHaveLength(31);
    expect(wakeModelName("åäö!.tflite")).toBe("aao");
    expect(wakeModelName("!!!.tflite")).toBeNull();
  });
  it("checks the manifest like the firmware", () => {
    expect(manifestProblem(new TextDecoder().decode(manifest()))).toEqual({ word: "Hej din horunge", cutoff: 0.97 });
    expect("problem" in manifestProblem("{")).toBe(true);
    expect("problem" in manifestProblem(new TextDecoder().decode(manifest({ sliding_window_size: 11 })))).toBe(true);
    expect("problem" in manifestProblem(new TextDecoder().decode(manifest({ feature_step_size: 15 })))).toBe(true);
    expect("problem" in manifestProblem(new TextDecoder().decode(manifest({ tensor_arena_size: 200000 })))).toBe(true);
  });
  it("needs one model and one manifest", () => {
    expect("problem" in pairWakeFiles([{ name: "a.tflite", bytes: tflite(100) }])).toBe(true);
    expect("problem" in pairWakeFiles([{ name: "a.tflite", bytes: new Uint8Array(100) }, { name: "a.json", bytes: manifest() }])).toBe(true);
    expect("problem" in pairWakeFiles([{ name: "a.tflite", bytes: tflite(201 * 1024) }, { name: "a.json", bytes: manifest() }])).toBe(true);
    const ok = pairWakeFiles([{ name: "Hej.json", bytes: manifest() }, { name: "hej_din_horunge.tflite", bytes: tflite(7000) }]);
    expect(ok).toMatchObject({ name: "hej_din_horunge", word: "Hej din horunge" });
  });
  it("uploads the model, then the manifest, in chunks the robot accepts", async () => {
    const w = pairWakeFiles([{ name: "x.tflite", bytes: tflite(7000) }, { name: "x.json", bytes: manifest() }]);
    if ("problem" in w) throw new Error(w.problem);
    const sent: Record<string, unknown>[] = [];
    await uploadWakeModel(w, async (b) => { sent.push(b); return { ok: true }; });
    expect(sent.map((b) => [b["file"], b["offset"]])).toEqual([["model", 0], ["model", 3072], ["model", 6144], ["manifest", 0]]);
    expect(sent.every((b) => String(b["data"]).length <= 4096 && b["action"] === "put" && b["name"] === "x")).toBe(true);
    expect(sent[0]!["total"]).toBe(7000);
    await expect(uploadWakeModel(w, async () => ({ ok: false, error: "not_a_tflite_model" }))).rejects.toThrow("not_a_tflite_model");
  });
});
