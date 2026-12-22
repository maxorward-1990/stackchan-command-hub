import type { Personality } from "./gemini-robot";
import { normalizeReactions, type ReactionTable } from "./reactions";
import { normalizeFaces, type ProfileFaces } from "./face-images";

/**
 * Task 17: a personality profile is a whole character – prompts, conversation reactions and the parts of the
 * Personlighet page that belong to the character (owner's choice 2026-11-30). Device settings (wake word on/off,
 * WakeNet tuning, touch menu, brightness, start tempo, logging) are never part of a profile and never changed by one.
 * Task 28 (2026-12-07): the wake phrase itself (firmware v112 `wake_model`, an owner-trained microWakeWord model, and
 * its `wake_cutoff_milli`) belongs to the character; a profile without one means the built-in "Hi Stack Chan".
 */
export const PROFILE_LOOK_KEYS = [
  "eye", "led", "sleep_face", "status_text", "listening_waves", "eyebrows", "cheeks",
  "listen_cue", "nod_on_start", "subtitles", "proximity_control", "proximity_threshold",
  "sleep_after_s", "screen_off_after_s", "wake_model", "wake_cutoff_milli", "content_mode", "voice",
] as const satisfies readonly (keyof Personality)[];
/** What a profile without its own wake phrase means: WakeNet "Hi Stack Chan", cutoff from the model manifest. */
export const WAKE_LOOK_DEFAULTS = { wake_model: "", wake_cutoff_milli: 0 } as const;
/** v123: a profile without a content mode is "standard", so switching never keeps the previous profile's "free". */
export const CONTENT_MODE_DEFAULT = { content_mode: "standard" } as const;
/** v123: a profile without its own voice uses the robot-wide one, never the previous profile's. */
export const VOICE_DEFAULT = { voice: "" } as const;
/** The look as stored/sent: the wake keys always present, so switching profile never keeps the previous phrase. */
export const withWakeDefaults = (look: ProfileLook): ProfileLook => ({ ...WAKE_LOOK_DEFAULTS, ...CONTENT_MODE_DEFAULT, ...VOICE_DEFAULT, ...look });
export type ProfileLookKey = (typeof PROFILE_LOOK_KEYS)[number];
export type ProfileLook = Partial<Pick<Personality, ProfileLookKey>>;
/** updated: ms since 1970 of the last save in a hub (2026-12-05 sync); missing in profiles saved before that. */
export type Profile = { id: string; name: string; system: string; persona: string; reactions?: ReactionTable; look?: ProfileLook; faces?: ProfileFaces; updated?: number };

// Language-neutral on purpose: the robot's speech-language setting decides the reply language. The old
// "Tala uteslutande på … svenska" forced Swedish answers to English questions even with "auto".
const BASE_SV = "Svara på samma språk som användaren just talade, svenska eller engelska. När du talar svenska: använd ren, naturlig rikssvenska med neutralt uttal, utan norska eller danska ord och utan regional dialekt.";
const OLD_BASE_SV = "Tala uteslutande på ren, naturlig svenska. Blanda aldrig in norska eller danska ord eller uttal. Använd neutral rikssvenska (standardsvenska) med neutralt uttal, utan regional dialekt eller brytning som småländska, skånska eller norrländska.";
/** Replaces the old forced-Swedish sentence in saved profiles and in the prompt read back from the robot. */
/** The language rule every new personality starts with. */
export const BASE_INSTRUCTIONS = BASE_SV;
export const migrateLanguagePrompt = (text: string) => text.split(OLD_BASE_SV).join(BASE_SV);
/**
 * Task 20 (owner 2026-12-03): the conversation rules that were tried on the robot via USB on 2026-12-01
 * (Kebnekaise answer 32 s -> 5 s, no needless search). "Använd" sends a profile's prompt, so every profile needs them.
 */
export const SHORT_ANSWERS_SV = "Svara kort: högst två till tre meningar, om jag inte ber om mer. Använd webbsökning bara för aktuella eller färska uppgifter (väder, nyheter, priser, resultat, händelser) eller när du verkligen inte vet; svara direkt på allmänkunskap som du redan kan. Läs inte upp långa källförteckningar; nämn högst en källa. Använd control_lights bara när jag i mina senaste ord uttryckligen ber om lampor, uttag eller scener; hämta aldrig lamplistan i förväg. När jag säger sluta lyssna, hejdå eller liknande: anropa end_session direkt utan andra verktyg.";
/** Storage flag: the rules are added to the saved built-in profiles once, so a later removal sticks. */
export const SHORT_ANSWERS_FLAG = "sc.profiles.short_answers_v2";
const DEFAULT_IDS = ["desk", "buddy", "tech", "research"];
const hasRules = (p: Profile) => p.system.includes("Svara kort: högst");
/** Appends the rules to every profile whose system prompt lacks them (marker: "Svara kort: högst"). */
export const addShortAnswers = (profiles: Profile[]): Profile[] =>
  profiles.map((p) => (hasRules(p) ? p : { ...p, system: [p.system.trim(), SHORT_ANSWERS_SV].filter(Boolean).join(" ") }));
/**
 * Owner 2026-12-03: the rules belong only in the built-in profiles, never in the owner's own characters.
 * Also undoes the first version (v1 flag), which had added them to every saved profile.
 */
export const shortAnswersForDefaults = (profiles: Profile[], undoV1: boolean): Profile[] =>
  profiles.map((p) => {
    if (DEFAULT_IDS.includes(p.id)) return addShortAnswers([p])[0]!;
    if (!undoV1 || !p.system.includes(SHORT_ANSWERS_SV)) return p;
    return { ...p, system: p.system.split(SHORT_ANSWERS_SV).join("").trim() };
  });
const DEFAULTS_BASE: Profile[] = [
  { id: "desk", name: "Skrivbordsassistent", system: BASE_SV + " Svara kort och sakligt, max 2–3 meningar.", persona: "Lugn, hjälpsam och rak. Inget smicker." },
  { id: "buddy", name: "Lekfull kompis", system: BASE_SV, persona: "Glad, nyfiken och skämtsam. Använd gester ofta och ställ gärna en motfråga." },
  { id: "tech", name: "Teknisk rådgivare", system: BASE_SV + " Skilj på verifierade fakta och uppskattningar. Säg när du inte vet.", persona: "Noggrann och utmanande. Peka ut svagheter i resonemang." },
  { id: "research", name: "Forskare", system: BASE_SV + " Använd lookup_wikipedia för faktafrågor där källa spelar roll och nämn källan. Säg tydligt vad som kommer från Wikipedia och vad som är din egen kunskap.", persona: "Saklig och källkritisk." },
];
export const DEFAULT_PROFILES: Profile[] = addShortAnswers(DEFAULTS_BASE);

/** The character part of the robot's personality settings; keys the firmware does not report are left out. */
export function pickLook(p: Partial<Personality>): ProfileLook {
  const out: Record<string, unknown> = {};
  for (const k of PROFILE_LOOK_KEYS) {
    const v = p[k];
    if (v !== undefined) out[k] = typeof v === "object" ? { ...v } : v;
  }
  return out as ProfileLook;
}

/**
 * Puts a profile's look onto the robot's settings; device settings stay, keys the robot lacks are not added.
 * A look without a wake phrase sets the built-in one (the robot does the same with profiles stored from now on).
 */
export function applyLook<T extends Partial<Personality>>(base: T, look: ProfileLook | undefined, robot: Partial<Personality> = base): T {
  if (!look) return base;
  const full = withWakeDefaults(look);
  const out: Record<string, unknown> = { ...base };
  for (const k of PROFILE_LOOK_KEYS) {
    const v = full[k];
    if (v === undefined || robot[k] === undefined) continue;
    out[k] = typeof v === "object" ? { ...(base[k] as object), ...v } : v;
  }
  return out as T;
}

/**
 * What POST /api/personality gets: only keys the connected firmware reported (`raw` = its GET answer),
 * so older firmware is not sent settings it rejects. Same rules the page used before profiles.
 */
export function personalityForRobot(p: Personality, raw: Partial<Personality>): Partial<Personality> {
  const { proximity_threshold_min: _min, wake_min_peak, wake_threshold_milli, ...rest } = p;
  const out: Partial<Personality> = { ...rest };
  if (typeof raw.wake_threshold_milli === "number") out.wake_threshold_milli = wake_threshold_milli ?? 490;
  if (typeof raw.wake_min_peak === "number") out.wake_min_peak = wake_min_peak ?? 1500;
  if (typeof raw.proximity_control !== "boolean") { delete out.proximity_control; delete out.proximity_threshold; }
  if (typeof raw.start_backlog_speed !== "number") delete out.start_backlog_speed;
  if (typeof raw.google_search !== "boolean") delete out.google_search;
  if (typeof raw.live_resume !== "boolean") delete out.live_resume;
  if (typeof raw.wake_word !== "boolean") {
    delete out.wake_word;
    if (typeof raw.status_text !== "boolean") { delete out.status_text; delete out.listening_waves; delete out.eyebrows; delete out.cheeks; }
  }
  return out;
}

/** Reads `sc.profiles`; old profiles (prompts only) stay valid, broken entries are dropped. */
export function normalizeProfiles(raw: unknown): Profile[] {
  if (!Array.isArray(raw)) return DEFAULT_PROFILES;
  const out: Profile[] = [];
  for (const x of raw) {
    if (!x || typeof x !== "object") continue;
    const r = x as { id?: unknown; name?: unknown; system?: unknown; persona?: unknown; reactions?: unknown; look?: unknown; faces?: unknown; updated?: unknown };
    if (typeof r.id !== "string" || typeof r.name !== "string") continue;
    const p: Profile = { id: r.id, name: r.name, system: migrateLanguagePrompt(String(r.system ?? "")), persona: String(r.persona ?? "") };
    if (r.reactions && typeof r.reactions === "object") p.reactions = normalizeReactions(r.reactions);
    if (r.look && typeof r.look === "object") p.look = pickLook(r.look as Partial<Personality>);
    const faces = normalizeFaces(r.faces);
    if (faces) p.faces = faces;
    if (typeof r.updated === "number" && Number.isFinite(r.updated) && r.updated > 0) p.updated = r.updated;
    out.push(p);
  }
  return out;
}

/** True when the profile still holds only prompts (made before task 17). */
export const isPromptOnly = (p: Profile) => !p.reactions && !p.look;

/**
 * Profiles made in the preview hub that the main hub lacks (by id, and by name so a copied profile is not
 * added twice); main's own profiles always win. Preview storage is only read, never changed.
 */
export function profilesMissingFrom(main: Profile[], previewRaw: unknown): Profile[] {
  if (!Array.isArray(previewRaw)) return [];
  const ids = new Set(main.map((p) => p.id));
  const names = new Set(main.map((p) => p.name.trim().toLowerCase()));
  return normalizeProfiles(previewRaw).filter((p) => !ids.has(p.id) && !names.has(p.name.trim().toLowerCase()));
}
