import { useState } from "react";
import { toast } from "sonner";
import { RefreshCw, Save, Power, MessageSquare, Monitor, Eraser, Ear, Sparkles } from "lucide-react";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { Label } from "@/components/ui/label";
import { Slider } from "@/components/ui/slider";
import { Switch } from "@/components/ui/switch";
import { Textarea } from "@/components/ui/textarea";
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select";
import { robot, VOICES, TOOL_TOGGLES, type Runtime } from "@/lib/gemini-robot";
import { Hardware } from "@/components/hub/Hardware";
import { RobotStatus } from "@/components/hub/RobotStatus";
import { WebSearchCard } from "@/components/hub/WebSearchCard";
import { WifiCard } from "@/components/hub/WifiCard";
import { useRobotConnection } from "./RobotConnection";
import { SPEECH_LANGUAGES, isSpeechLanguages } from "@/lib/audio-diagnostics";

export { migrateLanguagePrompt } from "@/lib/personality-profiles";

// v117: Live models the firmware knows (LiveModelPolicy); 3.1 is Google's "legacy" model since 2026-12-02.
const GEMINI_MODELS = [
  ["models/gemini-3.1-flash-live-preview", "Gemini 3.1 Flash Live (äldre, stabil)"],
  ["models/gemini-4-live", "Gemini 4 Live (nyast, december 2026)"],
] as const;

const run = async (label: string, fn: () => Promise<unknown>) => {
  try { await fn(); toast.success(label); } catch (e) { toast.error((e as Error).message); }
};

function SliderRow({ label, value, min, max, step = 1, unit = "", onChange }: { label: string; value: number; min: number; max: number; step?: number; unit?: string; onChange: (v: number) => void }) {
  return (
    <div className="space-y-2">
      <div className="flex justify-between text-sm"><Label>{label}</Label><span className="font-mono text-muted-foreground">{value}{unit}</span></div>
      <Slider value={[value]} min={min} max={max} step={step} onValueChange={([v]) => onChange(v ?? value)} />
    </div>
  );
}

export function RobotControl() {
  const [say, setSay] = useState("");
  const [screen, setScreen] = useState("");
  return (
    <div className="space-y-6">
      <div className="grid gap-4 lg:grid-cols-2">
        <Card>
          <CardHeader><CardTitle className="flex items-center gap-2 text-base"><MessageSquare className="size-4" />Samtal</CardTitle></CardHeader>
          <CardContent className="space-y-3">
            <form className="flex gap-2" onSubmit={(e) => { e.preventDefault(); void run("Skickat till Gemini", () => robot.say(say)); setSay(""); }}>
              <Input value={say} onChange={(e) => setSay(e.target.value)} placeholder="Fråga roboten något…" />
              <Button type="submit" disabled={!say.trim()}>Skicka fråga</Button>
            </form>
            <div className="flex flex-wrap gap-2">
              <Button variant="secondary" size="sm" onClick={() => run("Växlade lyssning", robot.toggleVoice)}><Ear />Väck / sov</Button>
              <Button variant="secondary" size="sm" onClick={() => run("Avbröt svaret", robot.interrupt)}><Power />Avbryt svar</Button>
              <Button variant="secondary" size="sm" onClick={() => run("Roboten tittar", robot.lookAndDescribe)}><Sparkles />Titta & beskriv</Button>
            </div>
          </CardContent>
        </Card>

        <Card>
          <CardHeader><CardTitle className="flex items-center gap-2 text-base"><Monitor className="size-4" />Robotens skärm</CardTitle></CardHeader>
          <CardContent className="space-y-3">
            <Textarea value={screen} onChange={(e) => setScreen(e.target.value)} placeholder="Text som visas på robotens skärm" rows={3} />
            <div className="flex gap-2">
              <Button size="sm" disabled={!screen.trim()} onClick={() => run("Visas på skärmen", () => robot.showText(screen))}><Monitor />Visa text</Button>
              <Button size="sm" variant="outline" onClick={() => run("Skärmen rensad", robot.clearScreen)}><Eraser />Rensa</Button>
            </div>
          </CardContent>
        </Card>
      </div>
      <Hardware />
      <details className="border-t pt-4"><summary className="mb-4 cursor-pointer text-sm font-semibold">Status & sensorer</summary><RobotStatus /></details>
    </div>
  );
}

export function RobotSettings() {
  const connection = useRobotConnection();
  const [loading, setLoading] = useState(false);
  const [rt, setRt] = useState<Runtime | null>(null);
  const load = () => run("Inställningar hämtade", async () => {
    setLoading(true);
    try {
      setRt(await robot.runtime());
    } finally { setLoading(false); }
  });
  const upd = (p: Partial<Runtime>) => setRt((r) => (r ? { ...r, ...p } : r));

  return (
    <div className="space-y-4">
      <div className="flex flex-wrap items-center justify-between gap-3 border-b pb-4">
        <p className="text-sm text-muted-foreground">{rt ? "Inställningar hämtade från roboten" : "Inga robotinställningar hämtade"}</p>
        <Button disabled={loading} onClick={() => connection.requestConnection(() => void load())}><RefreshCw className={loading ? "animate-spin" : ""} />{loading ? "Hämtar…" : connection.connected ? "Hämta från roboten" : "Anslut & hämta inställningar"}</Button>
      </div>
      <WifiCard />
      <p className="text-sm text-muted-foreground">Profiler, instruktioner och reaktioner finns nu under Personlighet.</p>

      {rt && (
        <Card>
          <CardHeader><CardTitle className="text-base">Förmågor</CardTitle>
            <CardDescription>{"tool_wikipedia" in rt
              ? "Avstängda förmågor skickas inte alls till Gemini, så den kan inte använda dem. Gäller från nästa samtal efter Spara – ingen omstart behövs."
              : "Kräver firmware v19. Uppdatera under Uppdatera roboten."}</CardDescription></CardHeader>
          {"tool_wikipedia" in rt && (
            <CardContent className="space-y-3">
              <div className="grid gap-3 sm:grid-cols-2">
                {TOOL_TOGGLES.map(([k, l, d]) => (
                  <div key={k} className="flex items-center justify-between gap-3 rounded-lg border p-3">
                    <div><Label htmlFor={k} className="text-sm">{l}</Label><p className="text-xs text-muted-foreground">{d}</p></div>
                    <Switch id={k} checked={!!rt[k]} onCheckedChange={(v) => upd({ [k]: v })} /></div>
                ))}
              </div>
              <Button variant="outline" onClick={() => run("Förmågor sparade", () => robot.saveRuntime(rt, false))}><Save />Spara förmågor</Button>
            </CardContent>
          )}
        </Card>
      )}

      <Card>
        <CardHeader><CardTitle className="text-base">Ljud, röst & lyssning</CardTitle>
          <CardDescription>{rt ? "Från v101 gäller volymen direkt när du sparar, mikrofon och brusfilter vid nästa lyssning och röst och lyssning vid nästa samtal. Äldre firmware behöver omstart." : "Klicka \"Hämta från roboten\" först."}</CardDescription></CardHeader>
        {rt && (
          <CardContent className="space-y-5">
            <div className="grid gap-5 md:grid-cols-2">
              <div className="space-y-2"><Label>Röst</Label>
                <Select value={rt.gemini_voice} onValueChange={(v) => upd({ gemini_voice: v })}>
                  <SelectTrigger><SelectValue /></SelectTrigger>
                  <SelectContent>{VOICES.map((v) => <SelectItem key={v} value={v}>{v}</SelectItem>)}</SelectContent>
                </Select></div>
              <div className="space-y-2"><Label htmlFor="gemini-model">Gemini-modell</Label>
                <Select value={rt.gemini_model} onValueChange={(v) => upd({ gemini_model: v })}>
                  <SelectTrigger id="gemini-model"><SelectValue /></SelectTrigger>
                  <SelectContent>
                    {GEMINI_MODELS.map(([id, label]) => <SelectItem key={id} value={id}>{label}</SelectItem>)}
                    {!GEMINI_MODELS.some(([id]) => id === rt.gemini_model) && <SelectItem value={rt.gemini_model}>{rt.gemini_model || "Standard"}</SelectItem>}
                  </SelectContent>
                </Select>
                <p className="text-xs text-muted-foreground">Gemini 4 Live kräver firmware v117 eller senare. Från v117 gäller bytet vid nästa samtal; äldre firmware behöver ”Spara och starta om”.</p>
              </div>
              {rt.speech_languages !== undefined && <div className="space-y-2">
                <Label htmlFor="speech-languages">Talade språk</Label>
                <Select value={rt.speech_languages} onValueChange={(v) => { if (isSpeechLanguages(v)) upd({ speech_languages: v }); }}>
                  <SelectTrigger id="speech-languages"><SelectValue /></SelectTrigger>
                  <SelectContent>{SPEECH_LANGUAGES.map(([key, label]) => <SelectItem key={key} value={key}>{label}</SelectItem>)}</SelectContent>
                </Select>
                <p className="text-xs text-muted-foreground">Svarar på språket du talar. Sparas på roboten och gäller vid nästa samtal, även utan omstart. Gemini kan fortfarande höra fel; detta är inte ett garanterat språkfilter.</p>
              </div>}
              <SliderRow label="Volym" value={rt.speaker_volume} min={0} max={255} onChange={(v) => upd({ speaker_volume: v })} />
              <SliderRow label="Mikrofonförstärkning" value={rt.mic_magnification} min={1} max={10} onChange={(v) => upd({ mic_magnification: v })} />
              <SliderRow label="Brusfilter" value={rt.mic_noise_filter_level} min={0} max={4} onChange={(v) => upd({ mic_noise_filter_level: v })} />
              <SliderRow label="Tystnad innan den svarar" value={rt.vad_silence_duration_ms} min={100} max={3000} step={50} unit=" ms" onChange={(v) => upd({ vad_silence_duration_ms: v })} />
              <SliderRow label="Ljud sparat före tal" value={rt.vad_prefix_padding_ms} min={0} max={2000} step={50} unit=" ms" onChange={(v) => upd({ vad_prefix_padding_ms: v })} />
            </div>
            <div className="grid gap-3 sm:grid-cols-2">
              {([
                ["vad_start_sensitivity_high", "Reagerar snabbt när jag börjar prata"],
                ["vad_end_sensitivity_low", "Väntar på helt tyst (rekommenderas: på – som v84, klipper inte meningar vid korta pauser)"],
                ["gemini_enabled", "Gemini på"],
              ] as const).map(([k, l]) => (
                <div key={k} className="flex items-center justify-between gap-3 rounded-lg border p-3"><Label htmlFor={k} className="text-sm">{l}</Label>
                  <Switch id={k} checked={rt[k]} onCheckedChange={(v) => upd({ [k]: v })} /></div>
              ))}
            </div>
            <div className="flex gap-2">
              <Button variant="outline" onClick={() => run("Sparat", () => robot.saveRuntime(rt, false))}><Save />Spara</Button>
              <Button onClick={() => run("Sparat – roboten startar om", () => robot.saveRuntime(rt, true))}><Power />Spara och starta om</Button>
            </div>
          </CardContent>
        )}
      </Card>
      <WebSearchCard hasKey={rt?.tavily_api_key} enabled={rt?.web_search_enabled} onEnabled={(v) => upd({ web_search_enabled: v })} onSaved={(v) => rt && upd({ tavily_api_key: v })} />
    </div>
  );
}
