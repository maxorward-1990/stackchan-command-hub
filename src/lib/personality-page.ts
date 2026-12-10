import type { Personality } from "./gemini-robot";
import { PROFILE_LOOK_KEYS, type Profile, type ProfileLook } from "./personality-profiles";

/**
 * 2026-12-10 Personlighet page: the robot's active personality is what the page edits, and one save bar
 * stores everything. These pure helpers decide what is shown and what counts as an unsaved change.
 */

/** A personality's character in one short line, cut at a word (cards and the "roboten är just nu" header). */
export function characterSummary(persona: string, max = 120): string {
  const t = persona.replace(/\s+/g, " ").trim();
  if (!t) return "Ingen beskrivning än – skriv hur den ska vara under \"Hur den är\".";
  if (t.length <= max) return t;
  const cut = t.lastIndexOf(" ", max - 1);
  return `${t.slice(0, cut > max / 2 ? cut : max - 1).replace(/[,;:]$/, "")}…`;
}

/** The phrase that wakes a personality: its own model name made readable, else the built-in one. */
export function wakePhrase(look: ProfileLook | undefined): string {
  const m = look?.wake_model?.trim();
  if (!m) return "Hi Stack Chan";
  const words = m.replace(/_v?\d+$/, "").replace(/_/g, " ").trim();
  return words ? words[0]!.toUpperCase() + words.slice(1) : m;
}

const LOOK = new Set<string>(PROFILE_LOOK_KEYS);
/** Settings that belong to the robot whatever personality it has (brightness, touch menu, wake on/off …). */
export function deviceSettings(p: Partial<Personality>): Partial<Personality> {
  return Object.fromEntries(Object.entries(p).filter(([k]) => !LOOK.has(k))) as Partial<Personality>;
}
export function deviceSettingsChanged(now: Partial<Personality>, saved: Partial<Personality> | null): boolean {
  return saved !== null && JSON.stringify(deviceSettings(now)) !== JSON.stringify(deviceSettings(saved));
}

/** What a personality consists of as the page shows it; two equal fingerprints mean nothing to save. */
export function profileFingerprint(parts: Omit<Profile, "id" | "updated">): string {
  const { name, system, persona, reactions, look, faces } = parts;
  return JSON.stringify({ name: name.trim(), system, persona, reactions: reactions ?? null, look: look ?? null, faces: faces ?? {} });
}

/** The local profile the robot runs, by its robot id (robot ids are derived from local ids). */
export function activeProfile(profiles: Profile[], robotActive: string | undefined, robotId: (id: string) => string): Profile | undefined {
  return robotActive ? profiles.find((p) => robotId(p.id) === robotActive) : undefined;
}
