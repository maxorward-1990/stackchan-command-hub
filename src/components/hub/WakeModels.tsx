import { useEffect, useState } from "react";
import { toast } from "sonner";
import { Trash2, Upload } from "lucide-react";
import { Button } from "@/components/ui/button";
import { Label } from "@/components/ui/label";
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select";
import { robot } from "@/lib/gemini-robot";
import { pairWakeFiles, uploadWakeModel, wakeModelLabel, type WakeModelList } from "@/lib/wake-models";
import { useRobotConnection } from "./RobotConnection";

const BUILT_IN = "__builtin__";
const CUTOFFS = [[0, "Från modellen"], [800, "0,80 – känsligast"], [900, "0,90"], [950, "0,95"], [970, "0,97"], [985, "0,985 – striktast"]] as const;

/**
 * Task 28 (firmware v112): which phrase wakes the robot. The choice belongs to the profile (saved with
 * "Uppdatera profilen"); the models themselves live on the robot and are uploaded here (.tflite + .json).
 */
export function WakeModels({ model, cutoff, disabled, onModel, onCutoff }: {
  model: string; cutoff: number; disabled: boolean;
  onModel: (name: string) => void; onCutoff: (milli: number) => void;
}) {
  const connection = useRobotConnection();
  const [list, setList] = useState<WakeModelList | null>(null);
  const [progress, setProgress] = useState("");
  const busy = disabled || progress !== "";
  const refresh = () => robot.wakeModels().then((l) => { setList(l?.ok ? l : null); return l; }).catch(() => { setList(null); return null; });
  useEffect(() => { if (connection.connected) void refresh(); else setList(null); }, [connection.connected]); // eslint-disable-line react-hooks/exhaustive-deps

  const upload = async (files: FileList | null) => {
    if (!files?.length) return;
    const read = await Promise.all([...files].map(async (f) => ({ name: f.name, bytes: new Uint8Array(await f.arrayBuffer()) })));
    const w = pairWakeFiles(read);
    if ("problem" in w) { toast.error(w.problem); return; }
    setProgress("Skickar…");
    try {
      await uploadWakeModel(w, robot.wakePost, (d, t) => setProgress(`Skickar ${w.name} ${d}/${t}`));
      await refresh();
      onModel(w.name);
      toast.success(`${w.word || w.name} finns nu på roboten och är vald. Spara profilen så följer den med profilen.`);
    } catch (e) { toast.error((e as Error).message); } finally { setProgress(""); }
  };
  const remove = async (name: string) => {
    setProgress("Tar bort…");
    try {
      const r = await robot.wakePost({ action: "delete", name });
      if (r["ok"] === false) throw new Error(String(r["error"]));
      await refresh();
      if (model === name) onModel("");
      toast.success(`${name} borttagen från roboten. Profiler som använder den väcks inte förrän du väljer ett annat ord.`);
    } catch (e) { toast.error((e as Error).message); } finally { setProgress(""); }
  };

  if (!list) return <p className="py-2 text-xs text-muted-foreground">{connection.connected ? "Egna väckningsord kräver firmware v112." : "Anslut roboten för att välja ett eget väckningsord."}</p>;
  const missing = model && !list.models.some((m) => m.name === model);
  const chosen = list.models.find((m) => m.name === model);
  return <div className="space-y-3 py-4">
    <div className="grid gap-4 sm:grid-cols-2">
      <div className="space-y-2"><Label htmlFor="wake-model">Väckningsord för profilen</Label>
        <Select disabled={busy} value={model || BUILT_IN} onValueChange={(v) => onModel(v === BUILT_IN ? "" : v)}>
          <SelectTrigger id="wake-model"><SelectValue /></SelectTrigger><SelectContent>
            <SelectItem value={BUILT_IN}>Hi Stack Chan (inbyggt)</SelectItem>
            {list.models.map((m) => <SelectItem key={m.name} value={m.name} disabled={!m.valid}>{wakeModelLabel(m)}</SelectItem>)}
            {missing && <SelectItem value={model}>{model} – saknas på roboten</SelectItem>}
          </SelectContent>
        </Select></div>
      {model && <div className="space-y-2"><Label htmlFor="wake-cutoff">Hur säker modellen måste vara</Label>
        <Select disabled={busy} value={String(cutoff)} onValueChange={(v) => onCutoff(Number(v))}>
          <SelectTrigger id="wake-cutoff"><SelectValue /></SelectTrigger><SelectContent>
            {CUTOFFS.map(([v, l]) => <SelectItem key={v} value={String(v)}>{v === 0 && chosen?.cutoff ? `${l} (${chosen.cutoff.toFixed(3).replace(".", ",")})` : l}</SelectItem>)}
            {!CUTOFFS.some(([v]) => v === cutoff) && <SelectItem value={String(cutoff)}>Egen inställning</SelectItem>}
          </SelectContent>
        </Select></div>}
    </div>
    {missing && <p className="text-xs text-amber-700 dark:text-amber-400">Modellen {model} finns inte på roboten – den lyssnar då inte efter något ord. Ladda upp den eller välj ett annat.</p>}
    <div className="flex flex-wrap items-center gap-2">
      <Button asChild size="sm" variant="outline" disabled={busy}><label className="cursor-pointer"><Upload />Ladda upp modell (.tflite + .json)
        <input type="file" multiple accept=".tflite,.json" className="sr-only" onChange={(e) => { void upload(e.target.files); e.target.value = ""; }} /></label></Button>
      {chosen && <Button size="sm" variant="ghost" disabled={busy} onClick={() => void remove(chosen.name)}><Trash2 />Ta bort {chosen.name} från roboten</Button>}
      <span className="text-xs text-muted-foreground">{progress}</span>
    </div>
    <p className="text-xs text-muted-foreground">Ordet hör till profilen: tryck "Uppdatera profilen" (eller "Spara på roboten" för bara nu), så byts det när du byter profil. En modell känner bara igen frasen den tränats på. Kräver att väckningsordet är påslaget ovan.</p>
  </div>;
}
