import { readFileSync } from "node:fs";
import { VOICE_LABELS } from "./gemini-robot";
import { describe, expect, it } from "vitest";
import { applyLook, normalizeProfiles, profilesMissingFrom, personalityForRobot, pickLook, isPromptOnly, DEFAULT_PROFILES } from "./personality-profiles";
import { STANDARD_REACTIONS } from "./reactions";
import type { Personality } from "./gemini-robot";

const robot: Personality = {
  sleep_after_s: 45, screen_off_after_s: 30, sleep_face: true, awake_brightness: 127, sleep_brightness: 40,
  subtitles: false, listen_cue: true, touch_menu: true, nod_on_start: false,
  status_text: true, listening_waves: true, eyebrows: true, cheeks: true, wake_word: false,
  proximity_control: false, proximity_threshold: 100, wake_min_peak: 1500, wake_threshold_milli: 460, start_backlog_speed: 4,
  led: { neutral: "default", listening: "default", thinking: "default", speaking: "default", happy: "default", angry: "default", sleep: "default" },
  eye: { neutral: "default", listening: "default", thinking: "default", speaking: "default", happy: "default", angry: "default", sleep: "default" },
};

describe("task 17 personality profiles", () => {
  it("a profile holds the character, never device settings", () => {
    const look = pickLook(robot);
    expect(look.eye).toEqual(robot.eye);
    expect(look.sleep_after_s).toBe(45);
    expect(look.proximity_threshold).toBe(100);
    for (const k of ["wake_word", "touch_menu", "awake_brightness", "sleep_brightness", "start_backlog_speed", "wake_threshold_milli"]) expect(look).not.toHaveProperty(k);
  });
  it("applying a profile keeps device settings and merges eye colours per state", () => {
    const tuned = { ...robot, touch_menu: false, awake_brightness: 200 };
    const next = applyLook(tuned, { subtitles: true, eye: { happy: "#FF0000" } as Personality["eye"], sleep_after_s: 600 });
    expect(next.subtitles).toBe(true);
    expect(next.sleep_after_s).toBe(600);
    expect(next.eye.happy).toBe("#FF0000");
    expect(next.eye.sleep).toBe("default");
    expect(next.touch_menu).toBe(false);
    expect(next.awake_brightness).toBe(200);
  });
  it("task 28: the wake phrase belongs to the profile, a profile without one means Hi Stack Chan", () => {
    const v112 = { ...robot, wake_model: "hej_din_horunge", wake_cutoff_milli: 950 };
    expect(pickLook(v112)).toMatchObject({ wake_model: "hej_din_horunge", wake_cutoff_milli: 950 });
    expect(applyLook(v112, { subtitles: true })).toMatchObject({ wake_model: "", wake_cutoff_milli: 0, wake_word: false });
    expect(applyLook({ ...robot, wake_model: "" }, { wake_model: "jarvis" }).wake_model).toBe("jarvis");
    expect(applyLook(robot, { subtitles: true })).not.toHaveProperty("wake_model");  // v111 firmware lacks the key
  });
  it("v123: the voice belongs to the profile and falls back to the robot-wide one", () => {
    const v123 = { ...robot, content_mode: "standard" as const, voice: "Orus" };
    expect(pickLook(v123)).toMatchObject({ voice: "Orus" });
    expect(applyLook(v123, { subtitles: true }).voice).toBe("");
    expect(applyLook({ ...v123, voice: "" }, { voice: "Charon" }).voice).toBe("Charon");
    expect(applyLook(robot, { voice: "Orus" })).not.toHaveProperty("voice");  // older firmware lacks the key
    const firmware = readFileSync("firmware/src/VoicePolicy.h", "utf8");
    for (const v of Object.keys(VOICE_LABELS)) expect(firmware).toContain(`"${v}"`);  // the robot accepts every choice
  });
  it("v123: the content mode belongs to the profile and falls back to standard", () => {
    const v123 = { ...robot, content_mode: "free" as const };
    expect(pickLook(v123)).toMatchObject({ content_mode: "free" });
    expect(applyLook(v123, { subtitles: true }).content_mode).toBe("standard");
    expect(applyLook({ ...v123, content_mode: "standard" as const }, { content_mode: "free" }).content_mode).toBe("free");
    expect(applyLook(robot, { content_mode: "free" })).not.toHaveProperty("content_mode");  // older firmware lacks the key
  });
  it("does not add settings the robot's firmware lacks", () => {
    const { proximity_control: _a, proximity_threshold: _b, ...old } = robot;
    const next = applyLook({ ...robot }, { proximity_control: true }, old);
    expect(next.proximity_control).toBe(false);
    expect(personalityForRobot(robot, old)).not.toHaveProperty("proximity_control");
  });
  it("sends only what the firmware reported", () => {
    const { wake_word: _w, status_text: _s, start_backlog_speed: _b, wake_min_peak: _p, wake_threshold_milli: _t, ...v46 } = robot;
    const out = personalityForRobot(robot, v46);
    for (const k of ["wake_word", "status_text", "eyebrows", "start_backlog_speed", "wake_min_peak", "wake_threshold_milli"]) expect(out).not.toHaveProperty(k);
    expect(personalityForRobot(robot, robot).wake_threshold_milli).toBe(460);
    expect(personalityForRobot({ ...robot, proximity_threshold_min: 5 }, robot)).not.toHaveProperty("proximity_threshold_min");
  });
  it("keeps old prompt-only profiles and drops broken entries", () => {
    const list = normalizeProfiles([{ id: "a", name: "Gammal", system: "S", persona: "P" }, null, { name: "utan id" },
      { id: "b", name: "Ny", system: "", persona: "", reactions: STANDARD_REACTIONS(), look: { subtitles: true, wake_word: true } }]);
    expect(list.map((p) => p.id)).toEqual(["a", "b"]);
    expect(isPromptOnly(list[0]!)).toBe(true);
    expect(list[1]!.reactions?.heard.gesture).toBe("nod");
    expect(list[1]!.look).toEqual({ subtitles: true });
    expect(normalizeProfiles("trasig")).toBe(DEFAULT_PROFILES);
  });
});

describe("task 17 part 2 profile faces", () => {
  it("keeps valid face pictures and drops broken ones", () => {
    const pic = btoa(String.fromCharCode(0xff, 0xd8, 0xff, 0xe0, 0xff, 0xd9));
    const [p] = normalizeProfiles([{ id: "a", name: "A", system: "", persona: "", faces: { angry: pic, sleep: "nope" } }]);
    expect(p?.faces).toEqual({ angry: pic });
    const [q] = normalizeProfiles([{ id: "b", name: "B", system: "", persona: "", faces: { sleep: "nope" } }]);
    expect(q).not.toHaveProperty("faces");
  });
});

describe("profilesMissingFrom", () => {
  it("returns preview profiles the main hub lacks, by id and name, with their faces", () => {
    const ms = { id: "ms1", name: "Michael Scott", system: "s", persona: "p", faces: { angry: "/9j/AAA" } };
    const dup = { id: "other-id", name: "skrivbordsassistent", system: "x", persona: "y" };
    const out = profilesMissingFrom(DEFAULT_PROFILES, [...DEFAULT_PROFILES, ms, dup, { broken: true }]);
    expect(out.map((p) => p.name)).toEqual(["Michael Scott"]);
  });
  it("ignores missing or broken preview storage", () => {
    expect(profilesMissingFrom(DEFAULT_PROFILES, null)).toEqual([]);
    expect(profilesMissingFrom(DEFAULT_PROFILES, "x")).toEqual([]);
  });
});

describe("task 20 short-answer rules", () => {
  it("are added once to profiles that lack them and kept in defaults", async () => {
    const { addShortAnswers, SHORT_ANSWERS_SV, DEFAULT_PROFILES } = await import("./personality-profiles");
    const once = addShortAnswers([{ id: "a", name: "A", system: "Var Michael. ", persona: "" }, { id: "b", name: "B", system: "", persona: "" }]);
    expect(once[0]!.system).toBe("Var Michael. " + SHORT_ANSWERS_SV);
    expect(once[1]!.system).toBe(SHORT_ANSWERS_SV);
    expect(addShortAnswers(once)).toEqual(once);
    expect(DEFAULT_PROFILES.every((p) => p.system.endsWith(SHORT_ANSWERS_SV))).toBe(true);
  });
  it("go only into built-in profiles and are removed again from own characters", async () => {
    const { shortAnswersForDefaults, SHORT_ANSWERS_SV } = await import("./personality-profiles");
    const own = { id: "x", name: "Michael", system: "Var Michael.", persona: "" };
    const desk = { id: "desk", name: "Skrivbord", system: "Kort.", persona: "" };
    const out = shortAnswersForDefaults([own, desk], false);
    expect(out[0]).toEqual(own);
    expect(out[1]!.system).toBe("Kort. " + SHORT_ANSWERS_SV);
    const undone = shortAnswersForDefaults([{ ...own, system: "Var Michael. " + SHORT_ANSWERS_SV }], true);
    expect(undone[0]!.system).toBe("Var Michael.");
  });
});
