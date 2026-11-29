/** v92: owner-defined conversation reactions, same names and rules as firmware/src/ReactionPolicy.h. */
export const REACTION_EVENTS = [
  ["heard", "Har hört frågan", "När Gemini börjar svara eller du tryckt klart."],
  ["thinking", "Tänker / väntar", "Inget ljud ännu efter 0,6 s, eller medan den söker och slår upp."],
  ["answer", "Börjar svara", "När rösten faktiskt hörs. Ett upplyft huvud sänks alltid här."],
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
export type Reaction = { emotion: ReactionEmotion; gesture: ReactionGesture };
export type ReactionTable = Record<ReactionEvent, Reaction>;

const has = <T extends readonly (readonly [string, ...string[]])[]>(list: T, v: unknown) => list.some(([k]) => k === v);
/** "lift" is only allowed while waiting (firmware lowers it when the voice starts). */
export const gestureAllowed = (event: ReactionEvent, gesture: ReactionGesture) => gesture !== "lift" || event === "heard" || event === "thinking";

const none = (): Reaction => ({ emotion: "none", gesture: "none" });
/** Neutral: no reactions, the robot behaves exactly as before v92. */
export const EMPTY_REACTIONS = (): ReactionTable =>
  Object.fromEntries(REACTION_EVENTS.map(([e]) => [e, none()])) as ReactionTable;
/** Starter template; the firmware default stays neutral. */
export const STANDARD_REACTIONS = (): ReactionTable => ({
  heard: { emotion: "none", gesture: "nod" },
  thinking: { emotion: "thinking", gesture: "lift" },
  answer: { emotion: "none", gesture: "none" },
  done: { emotion: "none", gesture: "none" },
  goodbye: { emotion: "none", gesture: "nod" },
  error: { emotion: "error", gesture: "shake" },
});

/** Reads the robot's table; unknown or invalid entries become "no change". */
export function normalizeReactions(raw: unknown): ReactionTable {
  const out = EMPTY_REACTIONS();
  if (!raw || typeof raw !== "object") return out;
  for (const [event] of REACTION_EVENTS) {
    const r = (raw as Record<string, unknown>)[event] as Partial<Reaction> | undefined;
    if (!r || typeof r !== "object") continue;
    if (has(REACTION_EMOTIONS, r.emotion)) out[event].emotion = r.emotion as ReactionEmotion;
    if (has(REACTION_GESTURES, r.gesture) && gestureAllowed(event, r.gesture as ReactionGesture)) out[event].gesture = r.gesture as ReactionGesture;
  }
  return out;
}
export const isNeutral = (t: ReactionTable) => REACTION_EVENTS.every(([e]) => t[e].emotion === "none" && t[e].gesture === "none");
