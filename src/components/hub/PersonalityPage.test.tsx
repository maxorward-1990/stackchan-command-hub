import { describe, expect, it, vi, beforeEach } from "vitest";
import { fireEvent, render, screen, waitFor, within } from "@testing-library/react";
import { DEFAULT_PROFILES, SHORT_ANSWERS_FLAG } from "@/lib/personality-profiles";

/** A fake robot that keeps personalities like firmware v109+ (list, get, put, apply) and personality settings. */
const fake = vi.hoisted(() => ({
  active: "buddy",
  connected: true,
  stored: {} as Record<string, string>,
  personality: {} as Record<string, unknown>,
  calls: [] as string[],
}));

vi.mock("./RobotConnection", () => ({
  useRobotConnection: () => ({ connected: fake.connected, requestConnection: (fn?: () => void) => fn?.() }),
}));
vi.mock("@/lib/gemini-robot", async (orig) => {
  const real = await orig<typeof import("@/lib/gemini-robot")>();
  const profile = () => JSON.parse(fake.stored[fake.active]!);
  const list = () => ({ ok: true, storage: "sd", max: 12, active: fake.active,
    profiles: Object.entries(fake.stored).map(([id, j]) => ({ id, name: JSON.parse(j).name, faces: {} })) });
  return {
    ...real,
    robot: {
      personality: async () => ({ personality: { ...fake.personality } }),
      savePersonality: async (p: Record<string, unknown>) => { fake.calls.push("savePersonality"); Object.assign(fake.personality, p); return { ok: true, personality: { ...fake.personality } }; },
      prompts: async () => ({ system_prompt: profile().system, persona_prompt: profile().persona }),
      reactions: async () => ({ ok: true, reactions: {} }),
      wakeModels: async () => ({ ok: true, models: [{ name: "hej_du", word: "Hej du", valid: true, cutoff: 0.97 }] }),
      profiles: async () => list(),
      profilesPost: async (b: Record<string, unknown>) => {
        fake.calls.push(`profiles:${String(b.action)}:${String(b.id)}`);
        if (b.action === "get") return { ok: true, json: fake.stored[String(b.id)] };
        if (b.action === "apply") { fake.active = String(b.id); const p = profile(); fake.personality.wake_model = p.look?.wake_model ?? ""; return list(); }
        if (b.action === "delete") { delete fake.stored[String(b.id)]; return list(); }
        if (b.action === "put") { if (typeof b.data === "string" && b.offset === 0) fake.stored[String(b.id)] = atob(String(b.data)); return { ok: true, complete: true }; }
        return { ok: true };
      },
      emotion: async () => ({ ok: true }),
    },
  };
});

import { PersonalityPage } from "./PersonalityPage";

// Node 22+ shadows jsdom's storage with an unusable global; the page keeps its personalities in localStorage.
const mem = new Map<string, string>();
const storage = { getItem: (k: string) => mem.get(k) ?? null, setItem: (k: string, v: string) => void mem.set(k, String(v)),
  removeItem: (k: string) => void mem.delete(k), clear: () => mem.clear(), key: (i: number) => [...mem.keys()][i] ?? null, get length() { return mem.size; } };
Object.defineProperty(globalThis, "localStorage", { value: storage, configurable: true });
Object.defineProperty(window, "localStorage", { value: storage, configurable: true });
globalThis.ResizeObserver ??= class { observe() {} unobserve() {} disconnect() {} } as unknown as typeof ResizeObserver;

beforeEach(() => {
  localStorage.clear();
  localStorage.setItem(SHORT_ANSWERS_FLAG, "1");
  fake.active = "buddy"; fake.calls = []; fake.connected = true;
  fake.stored = Object.fromEntries(DEFAULT_PROFILES.map((p) => [p.id, JSON.stringify({ ...p })]));
  fake.personality = { sleep_after_s: 45, screen_off_after_s: 30, sleep_face: true, awake_brightness: 127, sleep_brightness: 40, subtitles: false,
    listen_cue: true, touch_menu: true, nod_on_start: false, status_text: true, listening_waves: true, eyebrows: true, cheeks: true,
    wake_word: true, wake_model: "hej_du", wake_cutoff_milli: 950,
    led: Object.fromEntries(["neutral", "listening", "thinking", "speaking", "happy", "angry", "sleep"].map((s) => [s, "default"])),
    eye: Object.fromEntries(["neutral", "listening", "thinking", "speaking", "happy", "angry", "sleep"].map((s) => [s, "default"])) };
});

const header = () => screen.getByRole("heading", { name: "Personlighet" }).parentElement!;

describe("Personlighet page", () => {
  it("shows who the robot is now and edits that personality", async () => {
    render(<PersonalityPage />);
    await waitFor(() => expect(within(header()).getByText("Lekfull kompis")).toBeTruthy());
    const persona = await screen.findByLabelText("Personlighet och ton") as HTMLTextAreaElement;
    await waitFor(() => expect(persona.value).toMatch(/Glad, nyfiken/));
    expect(screen.queryByText(/Osparade/)).toBeNull();

    fireEvent.change(persona, { target: { value: "Lugn och torr." } });
    expect(await screen.findByText("Osparade ändringar i Lekfull kompis")).toBeTruthy();
    fireEvent.click(screen.getByRole("button", { name: "Spara" }));
    await waitFor(() => expect(screen.queryByText(/Osparade/)).toBeNull());
    expect(fake.calls).toContain("profiles:put:buddy");
    expect(fake.calls).toContain("profiles:apply:buddy");
    expect(JSON.parse(fake.stored.buddy!).persona).toBe("Lugn och torr.");
    expect(JSON.parse(fake.stored.buddy!).look.wake_model).toBe("hej_du");
  });

  it("switches personality with one click", async () => {
    render(<PersonalityPage />);
    await waitFor(() => expect(within(header()).getByText("Lekfull kompis")).toBeTruthy());
    const card = screen.getAllByText("Forskare")[0]!.closest("div.group") as HTMLElement;
    const switchButton = within(card).getByRole("button", { name: "Byt till" });
    await waitFor(() => expect(switchButton).not.toBeDisabled());  // disabled while the first sync with the robot runs
    fireEvent.click(switchButton);
    await waitFor(() => expect(within(header()).getByText("Forskare")).toBeTruthy(), { timeout: 4000 });
    expect(fake.calls).toContain("profiles:apply:research");
    await waitFor(() => expect((screen.getByLabelText("Personlighet och ton") as HTMLTextAreaElement).value).toBe("Saklig och källkritisk."));
    expect(screen.queryByText(/Osparade/)).toBeNull();
  });

  it("saves a robot-wide setting without touching the personality", async () => {
    render(<PersonalityPage />);
    const menu = await screen.findByLabelText("Håll inne för meny");
    await waitFor(() => expect(screen.getByLabelText("Personlighet och ton")).toBeTruthy());
    fireEvent.click(menu);
    expect(await screen.findByText("Osparade robotinställningar")).toBeTruthy();
    fireEvent.click(screen.getByRole("button", { name: "Spara" }));
    await waitFor(() => expect(screen.queryByText(/Osparade/)).toBeNull());
    expect(fake.calls).toContain("savePersonality");
    expect(fake.calls.some((c) => c.startsWith("profiles:put"))).toBe(false);
    expect(fake.personality.touch_menu).toBe(false);
  });

  it("refuses a new personality when the robot already has twelve", async () => {
    for (let i = 0; fake.stored && Object.keys(fake.stored).length < 12; i++) fake.stored[`extra${i}`] = JSON.stringify({ id: `extra${i}`, name: `Extra ${i}`, system: "", persona: "" });
    render(<PersonalityPage />);
    await waitFor(() => expect(within(header()).getByText("Lekfull kompis")).toBeTruthy());
    const add = screen.getByRole("button", { name: /Ny personlighet/ });
    await waitFor(() => expect(screen.getAllByText("Extra 0").length).toBeGreaterThan(0));
    fireEvent.click(add);
    fireEvent.change(document.getElementById("new-profile")!, { target: { value: "Kvällsläge" } });
    const create = screen.getByRole("button", { name: "Skapa och byt till" });
    await waitFor(() => expect(create).not.toBeDisabled());
    fireEvent.click(create);
    await new Promise((r) => setTimeout(r, 50));
    expect(fake.calls.some((c) => c.startsWith("profiles:put"))).toBe(false);
    expect(Object.keys(fake.stored)).toHaveLength(12);
    expect(localStorage.getItem("sc.profiles") ?? "").not.toMatch(/Kvällsläge/);
  });

  it("removes on the robot what was deleted while it was away", async () => {
    fake.connected = false;
    vi.spyOn(window, "confirm").mockReturnValue(true);
    const { rerender } = render(<PersonalityPage />);
    fireEvent.click(await screen.findByRole("button", { name: "Ta bort Forskare" }));
    await waitFor(() => expect(screen.queryByRole("button", { name: "Ta bort Forskare" })).toBeNull());
    expect(fake.stored["research"]).toBeTruthy();
    fake.connected = true;
    rerender(<PersonalityPage />);
    await waitFor(() => expect(fake.calls).toContain("profiles:delete:research"), { timeout: 4000 });
    expect(fake.stored["research"]).toBeUndefined();
    await waitFor(() => expect(within(header()).getByText("Lekfull kompis")).toBeTruthy());
    expect(screen.queryAllByText("Forskare")).toHaveLength(0);
  });
});
