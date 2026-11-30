import { useEffect, useState } from "react";
import { toast } from "sonner";
import { Save, Wand2, Eraser } from "lucide-react";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Button } from "@/components/ui/button";
import { Label } from "@/components/ui/label";
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select";
import { robot } from "@/lib/gemini-robot";
import {
  EMPTY_REACTIONS, FIXED_TIMING, REACTION_EMOTIONS, REACTION_EVENTS, REACTION_GESTURES, REACTION_TIMINGS, STANDARD_REACTIONS, V102_EVENTS,
  gestureAllowed, isNeutral, normalizeReactions, reactionsForRobot, supportsTiming,
  type Reaction, type ReactionEvent, type ReactionTable,
} from "@/lib/reactions";
import { useRobotConnection } from "./RobotConnection";

const ERRORS: Record<string, string> = {
  unknown_event: "Okänd händelse.", invalid_emotion: "Ogiltig min.", invalid_gesture: "Ogiltig rörelse för den händelsen.", invalid_timing: "Ogiltig tidpunkt.", save_failed: "Roboten kunde inte spara.",
};

/** v92: "when X happens in a conversation, show face Y and gesture Z". Saved on the robot, applied without restart. */
export function ReactionsEditor() {
  const { connected } = useRobotConnection();
  const [table, setTable] = useState<ReactionTable>(EMPTY_REACTIONS());
  const [loaded, setLoaded] = useState<boolean | null>(null); // null = not read, false = firmware without reactions
  const [v102, setV102] = useState(false); // firmware with follow-up, yes/no and timing
  useEffect(() => {
    if (!connected) { setLoaded(null); return; }
    robot.reactions().then((r) => { setTable(normalizeReactions(r.reactions)); setV102(supportsTiming(r.reactions)); setLoaded(true); }).catch(() => setLoaded(false));
  }, [connected]);
  const set = (e: ReactionEvent, patch: Partial<Reaction>) =>
    setTable((t) => {
      const next = { ...t[e], ...patch };
      if (!gestureAllowed(e, next.gesture, next.timing)) next.gesture = "none"; // e.g. "lift" when moved from "after" to "during"
      return { ...t, [e]: next };
    });
  const events = REACTION_EVENTS.filter(([e]) => v102 || !V102_EVENTS.includes(e));
  const save = async () => {
    try {
      const r = await robot.saveReactions(reactionsForRobot(table, v102));
      if (!r.ok) throw new Error(ERRORS[r.error ?? ""] ?? r.error ?? "Roboten kunde inte spara");
      setTable(normalizeReactions(r.reactions)); toast.success(isNeutral(table) ? "Neutral – inga reaktioner" : "Reaktioner sparade på roboten");
    } catch (e) { toast.error((e as Error).message); }
  };
  return <Card>
    <CardHeader><CardTitle className="text-base">Reaktioner i samtal</CardTitle>
      <CardDescription>{loaded === false
        ? "Kräver firmware v92."
        : "Vad roboten gör vid varje ögonblick i ett vanligt samtal. Allt på \"Ingen\" = som förut. Rörelser sker bara när mikrofonen är av, och aldrig i appar. Gäller direkt, ingen omstart."}
        {loaded && (v102
          ? " Tidpunkt: Före talet = rörelsen först, rösten väntar tills huvudet står still (högst 2,5 s). Under talet = samtidigt. Efter svaret = när svaret är uppläst, innan den lyssnar."
          : " Följdfråga, ja/nej-svar och tidpunkt kräver firmware v102.")}</CardDescription></CardHeader>
    <CardContent className="space-y-3">
      <div className="divide-y">
        {events.map(([e, label, hint]) => (
          <div key={e} className={`grid gap-2 py-2 sm:items-center ${v102 ? "sm:grid-cols-[1fr_9rem_12rem_9rem]" : "sm:grid-cols-[1fr_10rem_14rem]"}`}>
            <div><Label>{label}</Label><p className="text-xs text-muted-foreground">{hint}</p></div>
            <Select value={table[e].emotion} disabled={!loaded} onValueChange={(v) => set(e, { emotion: v as Reaction["emotion"] })}>
              <SelectTrigger aria-label={`Min: ${label}`}><SelectValue /></SelectTrigger>
              <SelectContent>{REACTION_EMOTIONS.map(([k, l]) => <SelectItem key={k} value={k}>{l}</SelectItem>)}</SelectContent>
            </Select>
            <Select value={table[e].gesture} disabled={!loaded} onValueChange={(v) => set(e, { gesture: v as Reaction["gesture"] })}>
              <SelectTrigger aria-label={`Rörelse: ${label}`}><SelectValue /></SelectTrigger>
              <SelectContent>{REACTION_GESTURES.filter(([k]) => gestureAllowed(e, k, table[e].timing)).map(([k, l]) => <SelectItem key={k} value={k}>{l}</SelectItem>)}</SelectContent>
            </Select>
            {v102 && (FIXED_TIMING[e]
              ? <span className="text-sm text-muted-foreground sm:px-3">{FIXED_TIMING[e]}</span>
              : <Select value={table[e].timing} disabled={!loaded} onValueChange={(v) => set(e, { timing: v as Reaction["timing"] })}>
                  <SelectTrigger aria-label={`Tidpunkt: ${label}`}><SelectValue /></SelectTrigger>
                  <SelectContent>{REACTION_TIMINGS.map(([k, l]) => <SelectItem key={k} value={k}>{l}</SelectItem>)}</SelectContent>
                </Select>)}
          </div>
        ))}
      </div>
      <div className="flex flex-wrap gap-2">
        <Button disabled={!loaded} onClick={() => void save()}><Save />Skicka till roboten</Button>
        <Button variant="outline" disabled={!loaded} onClick={() => setTable(STANDARD_REACTIONS())}><Wand2 />Använd mall: Standard</Button>
        <Button variant="outline" disabled={!loaded} onClick={() => setTable(EMPTY_REACTIONS())}><Eraser />Neutral</Button>
      </div>
    </CardContent>
  </Card>;
}
