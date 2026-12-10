import { describe, expect, it } from "vitest";
import { differingParts, downloadProfile, facesMatch, jsonChunks, pendingDeletes, pullProfile, robotFull, robotRefusal, readRobotProfile, sameProfileText, syncDecision, notInBrowser, notOnRobot, profileJson, profileProblem, robotProfileId, uploadProfile, type RobotProfileList } from "./robot-profiles";
import { normalizeProfiles, type Profile } from "./personality-profiles";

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
  it("task 28: a stored look always names its wake phrase, so switching never keeps the previous one", () => {
    expect(JSON.parse(profileJson(michael)).look).toMatchObject({ eye: "blue", wake_model: "", wake_cutoff_milli: 0 });
    expect(JSON.parse(profileJson({ ...michael, look: { wake_model: "jarvis" } })).look.wake_model).toBe("jarvis");
    const { look: _l, faces: _f, ...bare } = michael;
    expect(JSON.parse(profileJson(bare)).look).toBeUndefined();
    expect(sameProfileText(michael, { ...michael, look: { eye: "blue", wake_model: "" } as never })).toBe(true);
    expect(differingParts({ ...bare, look: { eye: "blue" } as never }, { ...bare, look: { eye: "blue", wake_model: "jarvis" } as never })).toEqual(["väckningsord"]);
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
    await expect(uploadProfile(michael, async () => ({ ok: false, error: "too_many_profiles" }))).rejects.toThrow(/högst 12 personligheter/);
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
  describe("two-way sync (2026-12-05)", () => {
    const pic = jpeg(5000);
    const base: Profile = { id: michael.id, name: "Michael", system: "Sök när jag ber.", persona: "Rolig", faces: { happy: pic } };
    const sizes = { happy: 5000 };
    const { faces: _f, ...bare } = base;
    it("keeps the stamp through storage and sends it to the robot", () => {
      expect(normalizeProfiles([{ ...base, updated: 42 }])[0]!.updated).toBe(42);
      expect(normalizeProfiles([{ ...base, updated: "x" }])[0]!.updated).toBeUndefined();
      expect(JSON.parse(profileJson({ ...base, updated: 42 })).updated).toBe(42);
    });
    it("compares text and pictures, not the stamp", () => {
      expect(sameProfileText({ ...base, updated: 1 }, { ...bare, updated: 9 })).toBe(true);
      expect(facesMatch(base.faces, sizes)).toBe(true);
      expect(facesMatch(base.faces, { happy: 4999 })).toBe(false);
      expect(facesMatch(undefined, {})).toBe(true);
      expect(facesMatch(undefined, { sleep: 10 })).toBe(false);
    });
    it("lets the newer side win and asks when nobody can tell", () => {
      const robotCopy: Profile = { ...base, system: "Ny text från roboten" };
      expect(syncDecision(base, { ...base }, sizes)).toBe("same");
      expect(syncDecision({ ...base, updated: 5 }, { ...robotCopy, updated: 9 }, sizes)).toBe("pull");
      expect(syncDecision(base, { ...robotCopy, updated: 9 }, sizes)).toBe("pull");
      expect(syncDecision({ ...base, updated: 9 }, robotCopy, sizes)).toBe("push");
      expect(syncDecision(base, robotCopy, sizes)).toBe("conflict");
      expect(syncDecision({ ...base, updated: 3 }, { ...robotCopy, updated: 3 }, sizes)).toBe("conflict");
      expect(syncDecision(base, { ...base }, {})).toBe("conflict");
      // A robot copy whose look predates the wake keys is rewritten, otherwise it keeps the last profile's phrase.
      const look = { subtitles: false };
      expect(syncDecision({ ...base, look }, { ...base, look }, sizes)).toBe("push");
      expect(syncDecision({ ...base, look }, { ...base, look: { ...look, wake_model: "", wake_cutoff_milli: 0 } }, sizes)).toBe("same");
      expect(differingParts(base, robotCopy, sizes)).toEqual(["instruktioner"]);
      expect(differingParts(base, { ...base, persona: "Lugn", name: "Mike" }, {})).toEqual(["namn", "personlighet", "ansiktsbilder"]);
    });
    it("reads only the text, and pulls pictures only when they differ", async () => {
      const actions: string[] = [];
      const bytes = Uint8Array.from(atob(pic), (c) => c.charCodeAt(0));
      const post = async (b: Record<string, unknown>) => {
        actions.push(b["action"] as string);
        if (b["action"] === "get") return { ok: true, json: profileJson({ ...base, system: "Robotens", updated: 7 }) };
        const o = b["offset"] as number, part = bytes.subarray(o, o + 3072);
        return { ok: true, total: bytes.length, data: btoa(String.fromCharCode(...part)) };
      };
      const entry = { id: michael.id, name: "Michael", faces: sizes };
      const remote = await readRobotProfile(entry, post);
      expect(remote).toMatchObject({ system: "Robotens", updated: 7 });
      expect(remote?.faces).toBeUndefined();
      expect(actions).toEqual(["get"]);
      const same = await pullProfile({ ...base, id: "local-id" }, remote!, entry, post);
      expect(same).toMatchObject({ id: "local-id", system: "Robotens", updated: 7, faces: { happy: pic } });
      expect(actions).toEqual(["get"]);
      const fetched = await pullProfile(bare, remote!, entry, post);
      expect(fetched.faces?.happy).toBe(pic);
      expect(actions.filter((a) => a === "face_get").length).toBe(2);
      expect(await readRobotProfile(entry, async () => ({ ok: true, json: "[1" }))).toBeNull();
    });
  });
  describe("stress test 2026-12-10", () => {
    const entry = (id: string) => ({ id, name: id.toUpperCase(), faces: {} });
    const list = (ids: string[], active: string | null = null): RobotProfileList => ({ ok: true, storage: "sd", active, max: 12, profiles: ids.map(entry) });
    const p = (id: string): Profile => ({ id, name: id, system: "", persona: "" });
    it("says in Swedish when the robot is full", () => {
      expect(robotRefusal("too_many_profiles", "Kväll")).toMatch(/högst 12 personligheter/);
      expect(robotRefusal("storage_full", "Kväll")).toMatch(/minne är fullt/);
      expect(robotRefusal("invalid_name", "Kväll")).toBe("Roboten svarade invalid_name för Kväll");
      const twelve = list(Array.from({ length: 12 }, (_, i) => `p${i}`));
      expect(robotFull(p("ny"), twelve)).toBe(true);
      expect(robotFull(p("p3"), twelve)).toBe(false);  // an update of one it has
      expect(robotFull(p("ny"), list(["a"]))).toBe(false);
      expect(robotFull(p("ny"), null)).toBe(false);
    });
    it("deletes on the robot what was removed offline, except its active one", () => {
      expect(pendingDeletes(["a", "b", "gone"], list(["a", "b", "c"], "b"))).toEqual({ remove: [entry("a")], keep: ["gone"] });
      expect(pendingDeletes([], list(["a"]))).toEqual({ remove: [], keep: [] });
    });
  });
});
