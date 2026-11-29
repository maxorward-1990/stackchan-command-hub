import { describe, expect, it } from "vitest";
import { EMPTY_REACTIONS, REACTION_EVENTS, STANDARD_REACTIONS, gestureAllowed, isNeutral, normalizeReactions } from "./reactions";

describe("v92 conversation reactions", () => {
  it("matches the firmware's events", () => {
    expect(REACTION_EVENTS.map(([e]) => e)).toEqual(["heard", "thinking", "answer", "done", "goodbye", "error"]);
  });
  it("is neutral by default and the standard template follows the agreed choreography", () => {
    expect(isNeutral(EMPTY_REACTIONS())).toBe(true);
    const s = STANDARD_REACTIONS();
    expect(s.heard.gesture).toBe("nod");
    expect(s.thinking).toEqual({ emotion: "thinking", gesture: "lift" });
    expect(s.goodbye.gesture).toBe("nod");
    expect(isNeutral(s)).toBe(false);
  });
  it("only lifts the head while waiting, like ReactionPolicy::allowed", () => {
    expect(gestureAllowed("thinking", "lift")).toBe(true);
    expect(gestureAllowed("answer", "lift")).toBe(false);
    for (const [e] of REACTION_EVENTS) for (const [, r] of Object.entries(STANDARD_REACTIONS())) expect(gestureAllowed(e, r.gesture) || r.gesture === "lift").toBe(true);
  });
  it("drops unknown values from the robot instead of failing", () => {
    const t = normalizeReactions({ heard: { emotion: "sleep", gesture: "little_dance" }, answer: { gesture: "lift" }, done: { emotion: "happy" } });
    expect(t.heard).toEqual({ emotion: "none", gesture: "none" });
    expect(t.answer.gesture).toBe("none");
    expect(t.done.emotion).toBe("happy");
    expect(normalizeReactions(null)).toEqual(EMPTY_REACTIONS());
  });
});
