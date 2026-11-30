/** v92: owner-defined conversation reactions, same names and rules as firmware/src/ReactionPolicy.h. */
export const REACTION_EVENTS = [
  ["heard", "Har hört frågan", "Du har pratat klart. Utan tryck märker roboten det först när svaret är på väg – välj \"Först – rösten väntar\" om rörelsen ska hinna före rösten."],
  ["follow_up", "Har hört en följdfråga", "Samma ögonblick, men från andra frågan i samma samtal. Lämna tomt så gäller raden ovan."],
  ["thinking", "Tänker", "Svaret dröjer mer än 0,6 s, eller den söker på nätet."],
  ["answer", "Börjar svara", "Rösten börjar höras. Gäller alla svar, utom när raden \"svaret börjar med ja/nej\" nedan passar."],
  ["answer_yes", "…och svaret börjar med ja", "Ja, absolut, visst … Det du väljer här används i stället för raden ovan; det du lämnar på \"Ingen\" tas från raden ovan. Rösten väntar högst 1,5 s på första ordet."],
  ["answer_no", "…och svaret börjar med nej", "Nej, nä, tyvärr … Fungerar som ja-raden."],
  ["done", "Svaret är klart", "Svaret är uppläst. Sedan börjar den lyssna (blå lyssnarmin) när rörelsen är klar."],
  ["goodbye", "Säger hejdå", "Du har bett den sluta. Mikrofonen är redan av. Efter hejdå-meningen går huvudet till mitten och den visar sovminen (tryck för att väcka)."],
  ["error", "Något går fel", "Samtalet bryts av ett fel. Efteråt visas felminen."],
] as const;
export type ReactionEvent = (typeof REACTION_EVENTS)[number][0];
export const REACTION_EMOTIONS = [
  ["none", "Ingen ändring"], ["neutral", "Neutral"], ["happy", "Glad"], ["thinking", "Tänker"],
  ["looking", "Tittar"], ["found", "Nöjd"], ["error", "Förvirrad"], ["listening", "Lyssnar"],
] as const;
export type ReactionEmotion = (typeof REACTION_EMOTIONS)[number][0];
export const REACTION_GESTURES = [
  ["none", "Ingen rörelse"], ["nod", "Nicka"], ["shake", "Skaka på huvudet"], ["tilt", "Luta nyfiket"],
  ["lift", "Titta upp lite (sänks när den pratar igen)"], ["look_left", "Titta lite vänster"], ["look_right", "Titta lite höger"], ["center", "Titta rakt fram"],
] as const;
export type ReactionGesture = (typeof REACTION_GESTURES)[number][0];
/** v102: when the reaction runs relative to the robot's speech (ReactionPolicy::Timing). */
export const REACTION_TIMINGS = [
  ["during", "Direkt"], ["before", "Först – rösten väntar"], ["after", "Efter svaret"],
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

/** The owner's choreography: nod first, think until the answer, happy face while answering. */
export const NOD_THINK_ANSWER = (): ReactionTable => ({
  ...EMPTY_REACTIONS(),
  heard: { emotion: "thinking", gesture: "nod", timing: "before" },
  thinking: { emotion: "thinking", gesture: "none", timing: "during" },
  answer: { emotion: "happy", gesture: "none", timing: "during" },
  goodbye: { emotion: "happy", gesture: "nod", timing: "during" },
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

/** Plain-Swedish label of a face/gesture ("visar Glad min och nickar"). */
const emotionLabel = (e: ReactionEmotion) => REACTION_EMOTIONS.find(([k]) => k === e)?.[1] ?? e;
const gestureLabel = (g: ReactionGesture) => REACTION_GESTURES.find(([k]) => k === g)?.[1] ?? g;
export function describeReaction(r: Pick<Reaction, "emotion" | "gesture">): string {
  const parts: string[] = [];
  if (r.emotion !== "none") parts.push(`min: ${emotionLabel(r.emotion)}`);
  if (r.gesture !== "none") parts.push(`rörelse: ${gestureLabel(r.gesture).toLowerCase()}`);
  return parts.join(", ");
}
const empty = (r: Reaction) => r.emotion === "none" && r.gesture === "none";

export type ConversationStep = { when: string; does: string[]; fixed?: boolean };
/**
 * The order a v102 robot actually runs a conversation turn in, for the "how it plays out" preview.
 * Mirrors GeminiLiveProbe: a "before" reaction holds the voice, an "after" reaction moves to the end of the answer,
 * the listening face always returns when the microphone opens, and a face stays until the next face.
 */
export function conversationSteps(t: ReactionTable, v102 = true): ConversationStep[] {
  const timing = (e: ReactionEvent) => (v102 ? t[e].timing : "during");
  const waitLine = (e: ReactionEvent) => (v102 && timing(e) === "before" && t[e].gesture !== "none" ? " – rösten väntar tills rörelsen är klar" : "");
  const later: string[] = [];
  const now = (e: ReactionEvent, prefix = "") => {
    if (empty(t[e])) return [];
    const line = `${prefix}${describeReaction(t[e])}`;
    if (timing(e) === "after" && e !== "done") { later.push(`${line} (flyttad hit: "efter svaret")`); return []; }
    return [line + waitLine(e)];
  };
  const steps: ConversationStep[] = [{ when: "Lyssnar på dig", does: ["Blå lyssnarmin med öron (alltid, rörs aldrig – mikrofonen är på)"], fixed: true }];
  const heard = now("heard");
  if (v102 && !empty(t.follow_up)) heard.push(...now("follow_up", "Från andra frågan i samtalet i stället: "));
  steps.push({ when: "Du har pratat klart", does: heard });
  steps.push({ when: "Inget svar efter 0,6 s, eller medan den söker", does: now("thinking") });
  const answer = now("answer");
  if (v102 && !empty(t.answer_yes)) answer.push(...now("answer_yes", "Om svaret börjar med ja: "));
  if (v102 && !empty(t.answer_no)) answer.push(...now("answer_no", "Om svaret börjar med nej: "));
  steps.push({ when: "Rösten börjar svara", does: answer });
  steps.push({ when: "Svaret är uppläst", does: [...later, ...now("done")] });
  steps.push({ when: "Lyssnar igen", does: ["Blå lyssnarmin tar över när rörelserna är klara"], fixed: true });
  const g = t.goodbye, gt = timing("goodbye");
  const bye = empty(g) ? [] : [`${describeReaction(g)}${gt === "before" && g.gesture !== "none" ? " – sedan hejdå-meningen" : gt === "after" ? " – efter hejdå-meningen" : " – medan den säger hejdå"}`];
  steps.push({ when: "När du säger hejdå (i stället för 5–6)", does: [...bye, "Huvudet till mitten, sovmin"] });
  return steps;
}
