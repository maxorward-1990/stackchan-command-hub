import { describe, expect, it } from "vitest";
import { downloadProfile, jsonChunks, notInBrowser, notOnRobot, profileJson, profileProblem, robotProfileId, uploadProfile, type RobotProfileList } from "./robot-profiles";
import type { Profile } from "./personality-profiles";

const jpeg = (n: number) => btoa(String.fromCharCode(0xff, 0xd8, 0xff, 0xe0, ...new Array(n - 6).fill(7), 0xff, 0xd9));
const michael: Profile = { id: "0f8c2b1e-3d4a-4b5c-9d6e-7f8091a2b3c4", name: "Michael Scott", system: "Var Michael. Åäö.", persona: "Rolig", look: { eye: "blue" } as never, faces: { happy: jpeg(5000) } };

describe("v109 robot profiles", () => {
  it("keeps ids safe and sends no pictures in the profile text", () => {
    expect(robotProfileId("desk")).toBe("desk");
    expect(robotProfileId("../a b")).toBe("ab");
    const j = JSON.parse(profileJson(michael));
    expect(j.faces).toBeUndefined();
    expect(j.name).toBe("Michael Scott");
    expect(j.system).toBe("Var Michael. Åäö.");
  });
  it("splits UTF-8 JSON into base64 chunks that decode on their own", () => {
    const big = "å".repeat(5000);
    const parts = jsonChunks(big);
    expect(parts.length).toBe(4);
    expect(parts.every((p) => p.data.length <= 4096 && p.total === 10000)).toBe(true);
    const bytes = parts.flatMap((p) => [...Uint8Array.from(atob(p.data), (c) => c.charCodeAt(0))]);
    expect(new TextDecoder().decode(Uint8Array.from(bytes))).toBe(big);
    expect(parts[1]!.offset).toBe(3072);
  });
  it("refuses what the robot would refuse", () => {
    expect(profileProblem(michael)).toBeNull();
    expect(profileProblem({ ...michael, name: " " })).toMatch(/namn/);
    expect(profileProblem({ ...michael, system: "x".repeat(4097) })).toMatch(/för långa/);
  });
  it("uploads text, only changed pictures, and removes dropped pictures", async () => {
    const sent: Record<string, unknown>[] = [];
    const post = async (b: Record<string, unknown>) => { sent.push(b); return { ok: true }; };
    await uploadProfile(michael, post, { id: michael.id, name: "Michael Scott", faces: { happy: 5000, sleep: 100 } });
    expect(sent.map((b) => b["action"])).toEqual(["put", "face_delete"]);
    sent.length = 0;
    await uploadProfile(michael, post);
    expect(sent.map((b) => b["action"])).toEqual(["put", "face", "face"]);
    expect(sent[2]!["offset"]).toBe(3072);
    await expect(uploadProfile(michael, async () => ({ ok: false, error: "too_many_profiles" }))).rejects.toThrow(/too_many_profiles/);
  });
  it("downloads a profile with its pictures", async () => {
    const pic = jpeg(5000);
    const bytes = Uint8Array.from(atob(pic), (c) => c.charCodeAt(0));
    const post = async (b: Record<string, unknown>) => {
      if (b["action"] === "get") return { ok: true, json: profileJson(michael) };
      const o = b["offset"] as number, part = bytes.subarray(o, o + 3072);
      return { ok: true, total: bytes.length, data: btoa(String.fromCharCode(...part)) };
    };
    const p = await downloadProfile({ id: michael.id, name: michael.name, faces: { happy: 5000 } }, post);
    expect(p?.name).toBe("Michael Scott");
    expect(p?.faces?.happy).toBe(pic);
    expect(p?.system).toBe(michael.system);
  });
  it("finds what is missing on either side", () => {
    const list: RobotProfileList = { ok: true, storage: "sd", active: null, max: 12, profiles: [{ id: "desk", name: "Skrivbord" }, { id: "pirate", name: "Pirat" }] };
    const local: Profile[] = [{ id: "desk", name: "Skrivbord", system: "", persona: "" }, michael];
    expect(notOnRobot(local, list).map((p) => p.name)).toEqual(["Michael Scott"]);
    expect(notInBrowser(local, list).map((p) => p.name)).toEqual(["Pirat"]);
    expect(notOnRobot(local, null)).toEqual([]);
  });
});
