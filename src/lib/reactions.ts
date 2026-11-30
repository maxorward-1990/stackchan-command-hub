/** v92: owner-defined conversation reactions, same names and rules as firmware/src/ReactionPolicy.h. */
export const REACTION_EVENTS = [
  ["heard", "Har hört frågan", "När Gemini börjar svara eller du tryckt klart."],
  ["follow_up", "Har hört en följdfråga", "Samma som ovan, men från andra frågan i samma samtal. Tom = som \"Har hört frågan\"."],
  ["thinking", "Tänker / väntar", "Inget ljud ännu efter 0,6 s, eller medan den söker och slår upp."],
  ["answer", "Börjar svara", "När rösten faktiskt hörs. Ett upplyft huvud sänks alltid här."],
  ["answer_yes", "Svarar ja", "Svaret börjar med ja/absolut/visst… Ersätter \"Börjar svara\" (min och rörelse var för sig). Rösten väntar högst 1,5 s på första ordet."],
  ["answer_no", "Svarar nej", "Svaret börjar med nej/nä/tyvärr… Ersätter \"Börjar svara\" på samma sätt."],
  ["done", "Svaret klart", "Innan den lyssnar igen. Den lyssnar först när rörelsen är klar."],
  ["goodbye", "Avslutar", "När du bett den sluta lyssna, efter sista meningen."],
  ["error", "Fel / fastnat", "När samtalet bryts av ett fel eller en timeout."],
] as const;
export type ReactionEvent = (typeof REACTION_EVENTS)[number][0];
export const REACTION_EMOTIONS = [
  ["none", "Ingen ändring"], ["neutral", "Neutral"], ["happy", "Glad"], ["thinking", "Tänker"],
  ["looking", "Tittar"], ["found", "Nöjd"], ["error", "Förvirrad"], ["listening", "Lyssnar"],
] as const;
export type ReactionEmotion = (typeof REACTION_EMOTIONS)[number][0];
export const REACTION_GESTURES = [
  ["none", "Ingen rörelse"], ["nod", "Nicka"], ["shake", "Skaka på huvudet"], ["tilt", "Luta nyfiket"],
  ["lift", "Titta upp lite (tills den svarar)"], ["look_left", "Titta lite vänster"], ["look_right", "Titta lite höger"], ["center", "Titta rakt fram"],
] as const;
export type ReactionGesture = (typeof REACTION_GESTURES)[number][0];
/** v102: when the reaction runs relative to the robot's speech (ReactionPolicy::Timing). */
export const REACTION_TIMINGS = [
  ["before", "Före talet"], ["during", "Under talet"], ["after", "Efter svaret"],
] as const;
export type ReactionTiming = (typeof REACTION_TIMINGS)[number][0];
/** Events whose timing is fixed by the firmware (done = always after the answer, error has no speech). */
export const FIXED_TIMING: Partial<Record<ReactionEvent, string>> = { done: "Efter svaret", error: "—" };
/** Events that only v102+ firmware knows; older firmware rejects the whole table if they are sent. */
export const V102_EVENTS: readonly ReactionEvent[] = ["follow_up", "answer_yes", "answer_no"];
export type Reaction = { emotion: ReactionEmotion; gesture: ReactionGesture; timing: ReactionTiming };
export type ReactionTable = Record<ReactionEvent, Reaction>;

const has = <T extends readonly (readonly [string, ...string[]])[]>(list: T, v: unknown) => list.some(([k]) => k === v);
/** Same as ReactionPolicy::allowed: "lift" while waiting, at a follow-up, or after the answer (lowered when the next answer starts). */
export const gestureAllowed = (event: ReactionEvent, gesture: ReactionGesture, timing: ReactionTiming = "during") =>
  gesture !== "lift" || ["heard", "thinking", "follow_up", "done"].includes(event) ||
  (timing === "after" && ["answer", "answer_yes", "answer_no"].includes(event));

const none = (): Reaction => ({ emotion: "none", gesture: "none", timing: "during" });
/** Neutral: no reactions, the robot behaves exactly as before v92. */
export const EMPTY_REACTIONS = (): ReactionTable =>
  Object.fromEntries(REACTION_EVENTS.map(([e]) => [e, none()])) as ReactionTable;
/** Starter template; the firmware default stays neutral. */
export const STANDARD_REACTIONS = (): ReactionTable => ({
  heard: { emotion: "none", gesture: "nod", timing: "during" },
  follow_up: none(),
  thinking: { emotion: "thinking", gesture: "lift", timing: "during" },
  answer: none(),
  answer_yes: none(),
  answer_no: none(),
  done: none(),
  goodbye: { emotion: "none", gesture: "nod", timing: "during" },
  error: { emotion: "error", gesture: "shake", timing: "during" },
});

/** Reads the robot's table; unknown or invalid entries become "no change". */
export function normalizeReactions(raw: unknown): ReactionTable {
  const out = EMPTY_REACTIONS();
  if (!raw || typeof raw !== "object") return out;
  for (const [event] of REACTION_EVENTS) {
    const r = (raw as Record<string, unknown>)[event] as Partial<Reaction> | undefined;
    if (!r || typeof r !== "object") continue;
    if (has(REACTION_EMOTIONS, r.emotion)) out[event].emotion = r.emotion as ReactionEmotion;
    if (has(REACTION_TIMINGS, r.timing)) out[event].timing = r.timing as ReactionTiming;
    if (has(REACTION_GESTURES, r.gesture) && gestureAllowed(event, r.gesture as ReactionGesture, out[event].timing)) out[event].gesture = r.gesture as ReactionGesture;
  }
  return out;
}
export const isNeutral = (t: ReactionTable) => REACTION_EVENTS.every(([e]) => t[e].emotion === "none" && t[e].gesture === "none");
/** v102 firmware lists the new events in GET /api/reactions. */
export const supportsTiming = (raw: unknown) => !!raw && typeof raw === "object" && "follow_up" in (raw as object);
/** What is sent to the robot: older firmware gets only its six events, without timing. */
export function reactionsForRobot(t: ReactionTable, v102: boolean): Record<string, Partial<Reaction>> {
  const out: Record<string, Partial<Reaction>> = {};
  for (const [e] of REACTION_EVENTS) {
    if (!v102 && V102_EVENTS.includes(e)) continue;
    const r = { ...t[e] };
    if (!gestureAllowed(e, r.gesture, r.timing)) r.gesture = "none";
    out[e] = v102 ? r : { emotion: r.emotion, gesture: r.gesture };
  }
  return out;
}
