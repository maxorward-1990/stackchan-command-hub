import { useEffect, useState } from "react";
import { toast } from "sonner";
import { Save, Wand2, Eraser } from "lucide-react";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Button } from "@/components/ui/button";
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select";
import { robot } from "@/lib/gemini-robot";
import {
  EMPTY_REACTIONS, FIXED_TIMING, NOD_THINK_ANSWER, REACTION_EMOTIONS, REACTION_EVENTS, REACTION_GESTURES, REACTION_TIMINGS, STANDARD_REACTIONS, V102_EVENTS,
  conversationSteps, gestureAllowed, isNeutral, normalizeReactions, reactionsForRobot, supportsTiming,
  type Reaction, type ReactionEvent, type ReactionTable,
} from "@/lib/reactions";
import { useRobotConnection } from "./RobotConnection";

const ERRORS: Record<string, string> = {
  unknown_event: "Okänd händelse.", invalid_emotion: "Ogiltig min.", invalid_gesture: "Ogiltig rörelse för den händelsen.", invalid_timing: "Ogiltig tidpunkt.", save_failed: "Roboten kunde inte spara.",
};

/**
 * v92/v102: "om X händer i samtalet, så visa min Y och gör rörelse Z" – one sentence per moment, plus a live
 * preview of the order the robot really runs them in. Saved on the robot, applied without restart.
 */
export type RobotReactions = ReturnType<typeof useRobotReactions>;
/** The robot's reaction table, read when connected; shared by the editor and the profile card (task 17). */
export function useRobotReactions() {
  const { connected } = useRobotConnection();
  const [table, setTable] = useState<ReactionTable>(EMPTY_REACTIONS());
  const [loaded, setLoaded] = useState<boolean | null>(null); // null = not read, false = firmware without reactions
  const [v102, setV102] = useState(false); // firmware with follow-up, yes/no and timing
  /** Reads the robot's table again (after a profile switch or to undo edits). */
  const reload = () => robot.reactions()
    .then((r) => { setTable(normalizeReactions(r.reactions)); setV102(supportsTiming(r.reactions)); setLoaded(true); })
    .catch(() => setLoaded(false));
  useEffect(() => {
    if (!connected) { setLoaded(null); return; }
    void reload();
  }, [connected]); // eslint-disable-line react-hooks/exhaustive-deps
  /** Sends a table; throws with a Swedish message on rejection. */
  const send = async (t: ReactionTable) => {
    const r = await robot.saveReactions(reactionsForRobot(t, v102));
    if (!r.ok) throw new Error(ERRORS[r.error ?? ""] ?? r.error ?? "Roboten kunde inte spara reaktionerna");
    setTable(normalizeReactions(r.reactions));
  };
  return { table, setTable, loaded, v102, send, reload };
}

/** `embedded`: part of the Personlighet page, saved by its save bar (no own send button). */
export function ReactionsEditor({ state, embedded = false }: { state: RobotReactions; embedded?: boolean }) {
  const { table, setTable, loaded, v102 } = state;
  const set = (e: ReactionEvent, patch: Partial<Reaction>) =>
    setTable((t) => {
      const next = { ...t[e], ...patch };
      if (!gestureAllowed(e, next.gesture, next.timing)) next.gesture = "none"; // e.g. "lift" when moved from "after" to "direkt"
      return { ...t, [e]: next };
    });
  const events = REACTION_EVENTS.filter(([e]) => v102 || !V102_EVENTS.includes(e));
  const save = async () => {
    try { await state.send(table); toast.success(isNeutral(table) ? "Neutral – inga reaktioner" : "Reaktioner sparade på roboten"); }
    catch (e) { toast.error((e as Error).message); }
  };
  const steps = conversationSteps(table, v102);
  return <Card>
    <CardHeader><CardTitle className="text-base">Reaktioner i samtal</CardTitle>
      <CardDescription>{loaded === false
        ? "Kräver firmware v92."
        : "Om något händer i samtalet, så visar roboten en min och/eller gör en rörelse. Det gör mycket för hur levande personligheten känns. En min ligger kvar tills nästa min; rörelser sker bara när mikrofonen är av."}
        {loaded && !v102 && " Följdfråga, ja/nej-svar och tidpunkt kräver firmware v102."}</CardDescription></CardHeader>
    <CardContent className="grid gap-6 lg:grid-cols-[minmax(0,1fr)_20rem]">
      <div className="space-y-3">
        <div className="divide-y">
          {events.map(([e, label, hint]) => (
            <div key={e} className={`space-y-2 py-3 ${e === "answer_yes" || e === "answer_no" ? "ml-6 border-l-2 pl-4" : ""}`}>
              <div>
                <p className="text-sm font-medium">{e === "answer_yes" || e === "answer_no" ? label : `Om: ${label.toLowerCase()}`}</p>
                <p className="text-xs text-muted-foreground">{hint}</p>
              </div>
              <div className="flex flex-wrap items-center gap-2 text-sm">
                <span className="text-muted-foreground">så visa</span>
                <Select value={table[e].emotion} disabled={!loaded} onValueChange={(v) => set(e, { emotion: v as Reaction["emotion"] })}>
                  <SelectTrigger className="w-36" aria-label={`Min: ${label}`}><SelectValue /></SelectTrigger>
                  <SelectContent>{REACTION_EMOTIONS.map(([k, l]) => <SelectItem key={k} value={k}>{l}</SelectItem>)}</SelectContent>
                </Select>
                <span className="text-muted-foreground">och gör</span>
                <Select value={table[e].gesture} disabled={!loaded} onValueChange={(v) => set(e, { gesture: v as Reaction["gesture"] })}>
                  <SelectTrigger className="w-52" aria-label={`Rörelse: ${label}`}><SelectValue /></SelectTrigger>
                  <SelectContent>{REACTION_GESTURES.filter(([k]) => gestureAllowed(e, k, table[e].timing)).map(([k, l]) => <SelectItem key={k} value={k}>{l}</SelectItem>)}</SelectContent>
                </Select>
                {v102 && <>
                  <span className="text-muted-foreground">när:</span>
                  {FIXED_TIMING[e]
                    ? <span className="text-muted-foreground">{FIXED_TIMING[e] === "—" ? "direkt" : FIXED_TIMING[e].toLowerCase()}</span>
                    : <Select value={table[e].timing} disabled={!loaded} onValueChange={(v) => set(e, { timing: v as Reaction["timing"] })}>
                        <SelectTrigger className="w-48" aria-label={`När: ${label}`}><SelectValue /></SelectTrigger>
                        <SelectContent>{REACTION_TIMINGS.map(([k, l]) => <SelectItem key={k} value={k}>{l}</SelectItem>)}</SelectContent>
                      </Select>}
                </>}
              </div>
            </div>
          ))}
        </div>
        <div className="flex flex-wrap gap-2">
          {!embedded && <Button disabled={!loaded} onClick={() => void save()}><Save />Skicka till roboten</Button>}
          {v102 && <Button variant="outline" disabled={!loaded} onClick={() => setTable(NOD_THINK_ANSWER())}><Wand2 />Mall: nicka, tänk, svara glad</Button>}
          <Button variant="outline" disabled={!loaded} onClick={() => setTable(STANDARD_REACTIONS())}><Wand2 />Mall: Standard</Button>
          <Button variant="outline" disabled={!loaded} onClick={() => setTable(EMPTY_REACTIONS())}><Eraser />Neutral</Button>
        </div>
      </div>
      <aside className="lg:sticky lg:top-4 lg:self-start">
        <p className="mb-2 text-sm font-medium">Så här blir en fråga och ett svar</p>
        <ol className="space-y-0">
          {steps.map((s, i) => (
            <li key={s.when} className="relative border-l-2 border-muted pb-3 pl-4 last:pb-0">
              <span className={`absolute -left-[7px] top-1 h-3 w-3 rounded-full ${s.fixed ? "bg-sky-500" : s.does.length ? "bg-primary" : "bg-muted"}`} />
              <p className="text-xs text-muted-foreground">{i + 1}. {s.when}</p>
              {s.does.length
                ? s.does.map((d) => <p key={d} className="text-sm">{d}</p>)
                : <p className="text-sm text-muted-foreground">(inget händer)</p>}
            </li>
          ))}
        </ol>
        <p className="mt-3 text-xs text-muted-foreground">En min ligger kvar tills nästa min visas. Rörelser sker aldrig när mikrofonen är på.</p>
      </aside>
    </CardContent>
  </Card>;
}
