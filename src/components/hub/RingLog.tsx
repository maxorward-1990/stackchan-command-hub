import { useState } from "react";
import { History, RefreshCw, Trash2 } from "lucide-react";
import { toast } from "sonner";
import { Card, CardContent, CardHeader, CardTitle } from "@/components/ui/card";
import { Button } from "@/components/ui/button";
import { robot } from "@/lib/gemini-robot";

/** v100: key events the robot saved on its SD card (wake word, touch interrupts, restarts), never conversation text. */
export function RingLog() {
  const [text, setText] = useState<string | null>(null);
  const [info, setInfo] = useState("");
  const [busy, setBusy] = useState(false);
  const run = async (body?: { lines?: number; clear?: boolean }) => {
    setBusy(true);
    try {
      const d = await robot.ringLog(body);
      if (!d.ok) { setText(null); setInfo(d.error === "no_sd_card" ? "Inget SD-kort i roboten – loggen sparas bara när ett kort sitter i." : `Fel: ${d.error ?? "okänt"}`); return; }
      if (d.cleared) { setText(""); setInfo("Loggen är rensad."); toast.success("Robotloggen rensad"); return; }
      setText(d.log || "");
      setInfo(`Start nr ${d.boot ?? "?"} · ${Math.round((d.file_bytes ?? 0) / 1024)} KB i aktuell fil${d.enabled === false ? " · loggning avstängd (sd_log)" : ""}`);
    } catch (e) { toast.error((e as Error).message); } finally { setBusy(false); }
  };
  return (
    <Card>
      <CardHeader className="flex-row items-center justify-between space-y-0">
        <CardTitle className="flex items-center gap-2 text-base"><History className="size-4" />Robotlogg (SD)</CardTitle>
        <div className="flex gap-2">
          <Button size="sm" variant="outline" onClick={() => run({ lines: 150 })} disabled={busy}><RefreshCw className={busy ? "animate-spin" : ""} />Hämta robotlogg</Button>
          <Button size="sm" variant="ghost" onClick={() => { if (confirm("Rensa robotens händelselogg på SD-kortet?")) run({ clear: true }); }} disabled={busy}><Trash2 />Rensa</Button>
        </div>
      </CardHeader>
      <CardContent className="space-y-2">
        {info && <p className="text-xs text-muted-foreground">{info}</p>}
        {text ? <pre className="max-h-96 overflow-auto whitespace-pre-wrap rounded-md bg-muted p-3 font-mono text-xs">{text}</pre>
          : text === "" ? <p className="text-sm text-muted-foreground">(tomt)</p>
          : <p className="text-sm text-muted-foreground">Visar viktiga händelser som roboten sparat på SD-kortet: väckningsord, avbrott via beröring, omstarter och tappade samtal. Raderna börjar med startnummer (b) och sekunder sedan start (t). Inget samtalsinnehåll sparas.</p>}
      </CardContent>
    </Card>
  );
}
