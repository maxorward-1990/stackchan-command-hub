import { describe, expect, it } from "vitest";
import { activeProfile, characterSummary, deviceSettings, deviceSettingsChanged, profileFingerprint, wakePhrase } from "./personality-page";
import type { Personality } from "./gemini-robot";

describe("characterSummary", () => {
  it("keeps short text and collapses whitespace", () => {
    expect(characterSummary("Glad,  nyfiken\noch skämtsam.")).toBe("Glad, nyfiken och skämtsam.");
  });
  it("cuts long text at a word", () => {
    const s = characterSummary("ord ".repeat(60), 40);
    expect(s.endsWith("…")).toBe(true);
    expect(s.length).toBeLessThanOrEqual(40);
    expect(s).not.toMatch(/or…$/);
  });
  it("explains an empty description", () => {
    expect(characterSummary("  ")).toMatch(/Ingen beskrivning/);
  });
});

describe("wakePhrase", () => {
  it("names own models readably and falls back to the built-in phrase", () => {
    expect(wakePhrase({ wake_model: "hej_du" })).toBe("Hej du");
    expect(wakePhrase({ wake_model: "hej_du_v2" })).toBe("Hej du");
    expect(wakePhrase({ wake_model: "" })).toBe("Hi Stack Chan");
    expect(wakePhrase(undefined)).toBe("Hi Stack Chan");
  });
});

describe("device settings", () => {
  const base = { sleep_after_s: 45, awake_brightness: 127, touch_menu: true, wake_word: true, subtitles: false } as Partial<Personality>;
  it("leave out what belongs to a personality", () => {
    expect(deviceSettings(base)).toEqual({ awake_brightness: 127, touch_menu: true, wake_word: true });
  });
  it("count only robot-wide changes", () => {
    expect(deviceSettingsChanged({ ...base, subtitles: true }, base)).toBe(false);
    expect(deviceSettingsChanged({ ...base, awake_brightness: 200 }, base)).toBe(true);
    expect(deviceSettingsChanged(base, null)).toBe(false);
  });
});

describe("profileFingerprint", () => {
  const p = { name: "Kompis", system: "s", persona: "p" };
  it("ignores surrounding spaces in the name and treats missing parts as empty", () => {
    expect(profileFingerprint({ ...p, name: " Kompis " })).toBe(profileFingerprint({ ...p, faces: {} }));
  });
  it("changes with any part", () => {
    expect(profileFingerprint({ ...p, look: { subtitles: true } })).not.toBe(profileFingerprint(p));
  });
});

describe("activeProfile", () => {
  it("finds the local profile the robot runs", () => {
    const ps = [{ id: "buddy", name: "B", system: "", persona: "" }, { id: "x", name: "X", system: "", persona: "" }];
    expect(activeProfile(ps, "x", (id) => id)?.name).toBe("X");
    expect(activeProfile(ps, undefined, (id) => id)).toBeUndefined();
  });
});
