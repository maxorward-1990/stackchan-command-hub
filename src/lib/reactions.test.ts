import { describe, expect, it } from "vitest";
import { EMPTY_REACTIONS, REACTION_EVENTS, STANDARD_REACTIONS, gestureAllowed, isNeutral, normalizeReactions, reactionsForRobot, supportsTiming } from "./reactions";

describe("v92 conversation reactions", () => {
  it("matches the firmware's events", () => {
    // Same keys as ReactionPolicy::kEventKeys (UI order differs).
    expect(REACTION_EVENTS.map(([e]) => e).sort()).toEqual(
      ["heard", "thinking", "answer", "done", "goodbye", "error", "follow_up", "answer_yes", "answer_no"].sort());
  });
  it("is neutral by default and the standard template follows the agreed choreography", () => {
    expect(isNeutral(EMPTY_REACTIONS())).toBe(true);
    const s = STANDARD_REACTIONS();
    expect(s.heard.gesture).toBe("nod");
    expect(s.thinking).toEqual({ emotion: "thinking", gesture: "lift", timing: "during" });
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
    expect(t.heard).toEqual({ emotion: "none", gesture: "none", timing: "during" });
    expect(t.answer.gesture).toBe("none");
    expect(t.done.emotion).toBe("happy");
    expect(normalizeReactions(null)).toEqual(EMPTY_REACTIONS());
  });
  it("v102: lift after the answer or at a follow-up, never while speaking", () => {
    expect(gestureAllowed("answer", "lift", "after")).toBe(true);
    expect(gestureAllowed("answer_yes", "lift", "before")).toBe(false);
    expect(gestureAllowed("follow_up", "lift")).toBe(true);
    expect(gestureAllowed("done", "lift")).toBe(true);
    expect(gestureAllowed("goodbye", "lift", "after")).toBe(false);
    const t = normalizeReactions({ answer: { gesture: "lift", timing: "after" }, answer_no: { gesture: "shake", timing: "before" }, heard: { timing: "soon" } });
    expect(t.answer).toEqual({ emotion: "none", gesture: "lift", timing: "after" });
    expect(t.answer_no.timing).toBe("before");
    expect(t.heard.timing).toBe("during");
  });
  it("sends older firmware only its six events without timing", () => {
    const t = STANDARD_REACTIONS();
    t.answer_yes = { emotion: "happy", gesture: "nod", timing: "before" };
    const old = reactionsForRobot(t, false);
    expect(Object.keys(old).sort()).toEqual(["answer", "done", "error", "goodbye", "heard", "thinking"]);
    expect(old["heard"]).toEqual({ emotion: "none", gesture: "nod" });
    const v102 = reactionsForRobot(t, true);
    expect(v102["answer_yes"]).toEqual({ emotion: "happy", gesture: "nod", timing: "before" });
    expect(supportsTiming({ heard: {}, follow_up: {} })).toBe(true);
    expect(supportsTiming({ heard: {} })).toBe(false);
  });
});

describe("conversation preview", async () => {
  const { conversationSteps } = await import("./reactions");
  it("shows the owner's scenario in running order", () => {
    const t = EMPTY_REACTIONS();
    t.heard = { emotion: "thinking", gesture: "nod", timing: "before" };
    t.answer = { emotion: "happy", gesture: "none", timing: "during" };
    t.answer_no = { emotion: "none", gesture: "lift", timing: "after" };
    const s = conversationSteps(t);
    expect(s.map((x) => x.when)).toEqual(["Lyssnar på dig", "Du har pratat klart", "Inget svar efter 0,6 s, eller medan den söker", "Rösten börjar svara", "Svaret är uppläst", "Lyssnar igen", "När du säger hejdå (i stället för 5–6)"]);
    expect(s[1]?.does[0]).toBe("min: Tänker, rörelse: nicka – rösten väntar tills rörelsen är klar");
    expect(s[3]?.does).toEqual(["min: Glad"]);
    expect(s[4]?.does[0]).toContain("Om svaret börjar med nej: rörelse: titta upp lite");
  });
});
