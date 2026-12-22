import { useEffect, useRef, useState } from "react";
import { toast } from "sonner";
import { Eye, ImagePlus, Plug, Save, Undo2, X } from "lucide-react";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { Switch } from "@/components/ui/switch";
import { Slider } from "@/components/ui/slider";
import { Label } from "@/components/ui/label";
import { Textarea } from "@/components/ui/textarea";
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select";
import { robot, PERSONALITY_STATES, VOICE_LABELS, type Personality, type PersonalityState } from "@/lib/gemini-robot";
import { useRobotConnection } from "./RobotConnection";
import { DEFAULT_EYE, FaceSimulator } from "./FaceSimulator";
import { ReactionsEditor, useRobotReactions } from "./ReactionsEditor";
import { ProfileCards, useProfileLibrary } from "./PersonalityProfiles";
import { WakeModels } from "./WakeModels";
import { BASE_INSTRUCTIONS, applyLook, migrateLanguagePrompt, personalityForRobot, pickLook, type Profile } from "@/lib/personality-profiles";
import { characterSummary, deviceSettingsChanged, profileFingerprint } from "@/lib/personality-page";
import { robotProfileId } from "@/lib/robot-profiles";
import { FACE_KEYS, FACE_LABELS, FACE_MAX_BASE64, sendFaces, type FaceKey, type ProfileFaces } from "@/lib/face-images";
import { fitJpeg } from "@/lib/jpeg-fit";

/**
 * 2026-12-10: the page answers three questions in order – who is the robot now (switch with one click), what is
 * this personality like (edit it), and how does the robot behave whatever personality it has. Everything is saved
 * by one save bar; the robot's active personality is what the editors show.
 */
const STATE_LABEL: Record<PersonalityState, string> = {
  neutral: "Vaken", listening: "Lyssnar", thinking: "Tänker", speaking: "Pratar", happy: "Glad", angry: "Arg / fel", sleep: "Sover",
};
const DEFAULTS: Personality = {
  sleep_after_s: 45, screen_off_after_s: 30, sleep_face: true, awake_brightness: 127, sleep_brightness: 40,
  subtitles: false, listen_cue: true, touch_menu: true, nod_on_start: false,
  status_text: true, listening_waves: true, eyebrows: true, cheeks: true, wake_word: false,
  proximity_control: false, proximity_threshold: 100,
  wake_min_peak: 1500, wake_threshold_milli: 490,
  led: Object.fromEntries(PERSONALITY_STATES.map((s) => [s, "default"])) as Personality["led"],
  eye: Object.fromEntries(PERSONALITY_STATES.map((s) => [s, "default"])) as Personality["eye"],
};
const ERRORS: Record<string, string> = {
  invalid_seconds: "Tider måste vara 0–3600 sekunder.", invalid_brightness: "Ljusstyrka måste vara 0–255.",
  invalid_led: "Ogiltig lampinställning.", invalid_eye_color: "Ogiltig ögonfärg.", save_failed: "Roboten kunde inte spara.",
  invalid_proximity_threshold: "Ogiltig närhetsgräns.",
  invalid_wake_min_peak: "Ogiltigt ljudskydd för väckning.", invalid_wake_threshold: "Ogiltig väckningskänslighet.",
  invalid_wake_model: "Ogiltigt namn på väckningsmodell.", invalid_wake_cutoff: "Ogiltig säkerhetsgräns för väckningsordet.",
  invalid_backlog_speed: "Starttempot måste vara 1–8 gånger realtid.",
};
const SLEEP_OPTIONS = [[15, "15 s"], [45, "45 s"], [120, "2 min"], [600, "10 min"], [0, "Aldrig"]] as const;
const OFF_OPTIONS = [[10, "10 s"], [30, "30 s"], [120, "2 min"], [0, "Aldrig"]] as const;

function Toggle({ id, label, hint, checked, onChange, disabled }: { id: string; label: string; hint: string; checked: boolean; onChange: (v: boolean) => void; disabled?: boolean }) {
  return <div className="flex items-start justify-between gap-4 py-2">
    <div><Label htmlFor={id}>{label}</Label><p className="text-xs text-muted-foreground">{hint}</p></div>
    <Switch id={id} checked={checked} disabled={disabled} onCheckedChange={onChange} />
  </div>;
}

export function PersonalityPage() {
  const connection = useRobotConnection();
  const connected = connection.connected;
  const [p, setP] = useState<Personality>(DEFAULTS);
  const [saved, setSaved] = useState<Personality | null>(null);
  const [raw, setRaw] = useState<Partial<Personality> | null>(null); // the robot's own answer: which keys its firmware knows
  const [sys, setSys] = useState("");
  const [persona, setPersona] = useState("");
  const [promptsRead, setPromptsRead] = useState(false);
  const [faces, setFaces] = useState<ProfileFaces>({});
  const [name, setName] = useState("");
  const [editingId, setEditingId] = useState<string | null>(null);
  /** Fingerprint of the personality as last loaded/saved; `rebase` asks for a new one once everything is read. */
  const [baseline, setBaseline] = useState<string | null>(null);
  const [rebase, setRebase] = useState(true);
  const [state, setState] = useState<PersonalityState>("listening");
  const reactions = useRobotReactions();
  const live = useRef({ editingId, dirty: false, reload: () => {} });
  const lib = useProfileLibrary({ onPulled: (pr) => { if (pr.id === live.current.editingId && !live.current.dirty) live.current.reload(); } });
  const editing = lib.profiles.find((x) => x.id === editingId);
  const busy = lib.busy;
  const set = <K extends keyof Personality>(k: K, v: Personality[K]) => setP((x) => ({ ...x, [k]: v }));

  /** The personality as the editors show it now. */
  const snapshot = (): Omit<Profile, "id"> => {
    const look = raw || editing?.look ? pickLook(p) : undefined;
    const table = reactions.loaded || editing?.reactions ? reactions.table : undefined;
    return { name: name.trim() || editing?.name || "", system: sys, persona,
      ...(table ? { reactions: table } : {}), ...(look ? { look } : {}), ...(Object.keys(faces).length ? { faces } : {}) };
  };
  const fingerprint = profileFingerprint(snapshot());
  const profileDirty = baseline !== null && fingerprint !== baseline;
  const deviceDirty = deviceSettingsChanged(p, saved);
  const dirty = profileDirty || deviceDirty;
  const ready = !!editing && !busy && (!connected || (raw !== null && promptsRead && reactions.loaded !== null));
  useEffect(() => { if (rebase && ready) { setBaseline(fingerprint); setRebase(false); } }, [rebase, ready, fingerprint]);

  const fail = (e: unknown) => {
    const msg = String((e as Error).message);
    toast.error(msg.includes("404") ? "Roboten har äldre firmware – flasha den rekommenderade versionen under Uppdatera roboten." : msg);
  };
  /** Reads what the robot runs now: settings, instructions and (optionally) reactions. */
  const readRobot = async (withReactions: boolean) => {
    const r = await robot.personality();
    const full = { ...DEFAULTS, ...r.personality };
    setRaw(r.personality); setP(full); setSaved(full);
    const pr = await robot.prompts().catch(() => null);
    if (pr) { setSys(migrateLanguagePrompt(pr.system_prompt ?? "")); setPersona(pr.persona_prompt ?? ""); }
    setPromptsRead(true);
    if (withReactions) await reactions.reload();
  };
  /** The editors now belong to `pr`; the robot's values stay as read, the browser adds name and pictures. */
  const adopt = (pr: Profile) => { setEditingId(pr.id); setName(pr.name); setFaces(pr.faces ?? {}); setRebase(true); };
  /** Without a robot: show a stored personality in the editors. */
  const choose = (pr: Profile) => {
    setEditingId(pr.id); setName(pr.name); setSys(pr.system); setPersona(pr.persona); setFaces(pr.faces ?? {});
    if (pr.reactions) reactions.setTable(pr.reactions);
    if (pr.look) setP((x) => applyLook(x, pr.look, raw ?? x));
  };

  useEffect(() => {
    if (connected) { readRobot(false).catch(fail); return; }
    setRaw(null); setSaved(null); setPromptsRead(false); setRebase(true);
  }, [connected]); // eslint-disable-line react-hooks/exhaustive-deps
  /** Connected: the page edits whatever personality the robot runs (also after a switch in its touch menu). */
  useEffect(() => {
    if (connected && lib.active && lib.active.id !== editingId) adopt(lib.active);
  }, [connected, lib.active?.id]); // eslint-disable-line react-hooks/exhaustive-deps

  const reload = () => {
    if (connected) connection.requestConnection(async () => {
      lib.setBusy(true);
      try { await readRobot(true); if (editing) adopt(editing); } catch (e) { fail(e); } finally { lib.setBusy(false); }
    });
    else if (editing) { choose(editing); setRebase(true); }
  };
  live.current = { editingId, dirty, reload };

  const confirmDiscard = () => !dirty || window.confirm(`Ändringarna i ${editing?.name ?? "personligheten"} är inte sparade och försvinner. Fortsätta?`);
  const switchTo = (pr: Profile) => {
    if (!confirmDiscard()) return;
    if (!connected) { choose(pr); setRebase(true); return; }
    connection.requestConnection(async () => {
      lib.setBusy(true);
      try {
        if (!lib.robotList) {  // firmware before v109: the robot keeps no personalities, so send this one with Spara
          choose(pr); setBaseline("");
          toast("Tryck Spara för att skicka personligheten till roboten.");
          return;
        }
        await lib.apply(pr);
        await readRobot(true);
        adopt(pr);
        toast.success(`Nu är roboten ${pr.name}. Utseendet ändras direkt, sättet att prata från nästa samtal.`);
      } catch (e) { fail(e); } finally { lib.setBusy(false); lib.setProgress(""); }
    });
  };
  const create = (newName: string, blank: boolean) => {
    if (blank && !confirmDiscard()) return;
    const pr: Profile = { ...snapshot(), id: crypto.randomUUID(), name: newName, ...(blank ? { system: BASE_INSTRUCTIONS, persona: "" } : {}), updated: Date.now() };
    if (!connected || !lib.robotList) { lib.store([...lib.profiles, pr]); choose(pr); setRebase(true); toast.success(`${newName} skapad – beskriv den nedan och spara.`); return; }
    if (lib.full(pr)) { toast.error(`Roboten rymmer högst ${lib.robotList.max} personligheter. Ta bort någon först.`); return; }
    connection.requestConnection(async () => {
      lib.setBusy(true);
      try {
        await lib.save(pr);
        await lib.apply(pr);
        await readRobot(true);
        adopt(pr);
        toast.success(`${newName} skapad och aktiv – ändra den nedan.`);
      } catch (e) { fail(e); } finally { lib.setBusy(false); lib.setProgress(""); }
    });
  };
  const persist = async (next: Personality, base: Partial<Personality>) => {
    const r = await robot.savePersonality(personalityForRobot(next, base));
    if (!r.ok || !r.personality) throw new Error(ERRORS[r.error ?? ""] ?? r.error ?? "Kunde inte spara");
    setP({ ...DEFAULTS, ...r.personality }); setSaved({ ...DEFAULTS, ...r.personality });
  };
  const save = () => {
    const pr: Profile | null = editing ? { ...snapshot(), id: editing.id, updated: Date.now() } : null;
    if (!connected) {
      if (!pr) return;
      lib.store(lib.profiles.map((x) => (x.id === pr.id ? pr : x))); setRebase(true);
      toast.success("Sparat i webbläsaren. Det skickas till roboten nästa gång den ansluts.");
      return;
    }
    connection.requestConnection(async () => {
      lib.setBusy(true);
      try {
        if (raw) await persist(p, raw);
        if (pr && (profileDirty || baseline === "")) {
          if (lib.robotList) {
            await lib.save(pr);
            if (lib.active?.id === pr.id) await robot.profilesPost({ action: "apply", id: robotProfileId(pr.id) });
          } else {  // firmware before v109
            lib.store(lib.profiles.map((x) => (x.id === pr.id ? pr : x)));
            await robot.savePrompts(sys, persona);
            if (reactions.loaded) await reactions.send(reactions.table);
            const status = await robot.faces().catch(() => null);
            if (status?.ok) await sendFaces(faces, status.faces ?? [], robot.facesPost, (d, t) => lib.setProgress(`Skickar ansiktsbilder ${d}/${t}`));
          }
        }
        setRebase(true);
        toast.success(profileDirty ? "Sparat. Utseende och reaktioner gäller direkt, ändrad text från nästa samtal." : "Sparat – gäller direkt.");
      } catch (e) { fail(e); } finally { lib.setBusy(false); lib.setProgress(""); }
    });
  };

  const pickFace = async (key: FaceKey, file: File | undefined) => {
    if (!file) return;
    try { const b64 = await fitJpeg(file, FACE_MAX_BASE64); setFaces((f) => ({ ...f, [key]: b64 })); }
    catch (e) { toast.error((e as Error).message); }
  };
  const removeFace = (key: FaceKey) => setFaces((f) => { const n = { ...f }; delete n[key]; return n; });
  const showOnRobot = () => connection.requestConnection(async () => { try { await robot.emotion(state); } catch (e) { fail(e); } });

  const led = p.led[state];
  const ledKind = led === "off" ? "off" : led.startsWith("solid:") ? "solid" : led.startsWith("pulse:") ? "pulse" : "default";
  const ledColor = led.includes(":") ? (led.split(":")[1] ?? "#FFFFFF") : "#FFFFFF";
  const eye = p.eye[state];
  const shownName = name.trim() || editing?.name || "";

  return <div className="space-y-6 pb-4">
    <header className="space-y-1">
      <h2 className="text-2xl font-semibold">Personlighet</h2>
      {connected
        ? lib.active
          ? <p className="text-muted-foreground">Roboten är just nu <b className="text-foreground">{lib.active.name}</b> – {characterSummary(lib.active.persona, 160)}</p>
          : <p className="text-muted-foreground">{lib.listRead ? "Roboten har ingen vald personlighet – välj en nedan." : "Läser vilken personlighet roboten har…"}</p>
        : <div className="flex flex-wrap items-center gap-3 text-muted-foreground"><span>Anslut roboten för att se och byta vem den är. Utan robot ändrar du bara kopian i webbläsaren.</span>
            <Button size="sm" variant="outline" onClick={() => connection.requestConnection()}><Plug />Anslut</Button></div>}
    </header>

    <ProfileCards lib={lib} editingId={editingId} connected={connected} onSwitch={switchTo} onCreate={create} />

    {editing && <>
      <div className="space-y-1 border-t pt-6">
        <h2 className="text-xl font-semibold">{connected && lib.active?.id === editing.id ? `Ändra ${shownName}` : `Ändra ${shownName} (i webbläsaren)`}</h2>
        <p className="text-sm text-muted-foreground">Allt i det här avsnittet hör till {shownName} och följer med när du byter personlighet. Spara med knappen som dyker upp längst ner.</p>
      </div>

      <Card>
        <CardHeader><CardTitle>Hur {shownName} är</CardTitle>
          <CardDescription>Det här styr mest hur roboten upplevs: ton, humor, hur mycket den pratar. Ny text gäller från nästa samtal.</CardDescription></CardHeader>
        <CardContent className="space-y-4">
          <div className="max-w-sm space-y-1"><Label htmlFor="profile-name">Namn</Label><Input id="profile-name" value={name} onChange={(e) => setName(e.target.value)} /></div>
          <div className="space-y-1"><Label htmlFor="profile-persona">Personlighet och ton</Label>
            <p className="text-xs text-muted-foreground">Beskriv karaktären med några ord, t.ex. ”Lugn och saklig, lite torr humor” eller ”Glad och lekfull, ställer motfrågor”.</p>
            <Textarea id="profile-persona" rows={3} value={persona} onChange={(e) => setPersona(e.target.value)} /></div>
          <div className="space-y-1"><Label htmlFor="profile-system">Instruktioner</Label>
            <p className="text-xs text-muted-foreground">Regler och kunskap: hur långa svaren ska vara, vad den ska undvika, vad den ska veta om dig.</p>
            <Textarea id="profile-system" rows={6} value={sys} onChange={(e) => setSys(e.target.value)} /></div>
          {typeof raw?.content_mode === "string"
            ? <div className="rounded-md border p-3"><Toggle id="content_mode" label="Fritt läge"
                hint="På: får svära, vara elak, rå och provocerande, ha mörk humor och spela onda karaktärer utan att mildra. Av: som vanligt. I båda lägena gäller robotens fasta gräns: aldrig uppmana till, försvara eller skämta gillande om övergrepp mot barn, våldtäkt, sexuellt ofredande eller tvång. Googles egna filter gäller också."
                checked={p.content_mode === "free"} onChange={(v) => set("content_mode", v ? "free" : "standard")} /></div>
            : <p className="text-xs text-muted-foreground">{connected ? "Fritt läge kräver firmware v123." : "Anslut roboten för att välja fritt läge."}</p>}
          {typeof raw?.voice === "string"
            ? <div className="max-w-sm space-y-1"><Label htmlFor="profile-voice">Röst</Label>
                <p className="text-xs text-muted-foreground">Rösten {shownName} talar med. Standard = rösten under Inställningar. Gäller från nästa samtal.</p>
                <Select value={p.voice || "default"} onValueChange={(v) => set("voice", v === "default" ? "" : v)}>
                  <SelectTrigger id="profile-voice"><SelectValue /></SelectTrigger>
                  <SelectContent><SelectItem value="default">Robotens standardröst</SelectItem>
                    {Object.entries(VOICE_LABELS).map(([v, l]) => <SelectItem key={v} value={v}>{l}</SelectItem>)}</SelectContent>
                </Select></div>
            : <p className="text-xs text-muted-foreground">{connected ? "Egen röst per personlighet kräver firmware v123." : "Anslut roboten för att välja röst."}</p>}
        </CardContent>
      </Card>

      <ReactionsEditor state={reactions} embedded />

      <Card>
        <CardHeader><CardTitle>Utseende</CardTitle><CardDescription>Ögon, lampor och ansikte för varje läge. Förhandsvisningen är en kopia av robotens ritning.</CardDescription></CardHeader>
        <CardContent className="space-y-6">
          <div className="grid gap-6 lg:grid-cols-[minmax(0,380px)_minmax(0,1fr)]">
            <div className="space-y-3">
              <FaceSimulator p={p} state={state} subtitle="Hej! Idag blir det soligt i Stockholm med upp till tolv grader." />
              <div className="flex flex-wrap gap-1.5" role="group" aria-label="Läge">
                {PERSONALITY_STATES.map((s) => <Button key={s} size="sm" variant={s === state ? "secondary" : "ghost"} aria-pressed={s === state} onClick={() => setState(s)}>{STATE_LABEL[s]}</Button>)}
              </div>
              <Button variant="outline" size="sm" disabled={!connected} onClick={showOnRobot}><Eye />Visa läget på roboten</Button>
            </div>
            <div className="space-y-4">
              <p className="text-sm font-medium">Läget ”{STATE_LABEL[state]}”</p>
              <div className="grid gap-4 sm:grid-cols-2">
                <div className="space-y-2"><Label htmlFor="eye">Ögonfärg</Label>
                  <div className="flex items-center gap-2">
                    <input id="eye" type="color" className="h-9 w-14 cursor-pointer rounded border bg-transparent" value={eye === "default" ? DEFAULT_EYE[state] : eye}
                      onChange={(e) => set("eye", { ...p.eye, [state]: e.target.value.toUpperCase() })} />
                    <Button size="sm" variant="ghost" disabled={eye === "default"} onClick={() => set("eye", { ...p.eye, [state]: "default" })}>Standard</Button>
                  </div></div>
                <div className="space-y-2"><Label>Lamporna på ovansidan</Label>
                  <div className="flex items-center gap-2">
                    <Select value={ledKind} onValueChange={(v) => set("led", { ...p.led, [state]: v === "default" || v === "off" ? v : `${v}:${ledColor}` })}>
                      <SelectTrigger className="w-36"><SelectValue /></SelectTrigger>
                      <SelectContent><SelectItem value="default">Standardeffekt</SelectItem><SelectItem value="solid">Fast färg</SelectItem><SelectItem value="pulse">Pulserande</SelectItem><SelectItem value="off">Släckt</SelectItem></SelectContent>
                    </Select>
                    {(ledKind === "solid" || ledKind === "pulse") && <input aria-label="Lampfärg" type="color" className="h-9 w-14 cursor-pointer rounded border bg-transparent" value={ledColor}
                      onChange={(e) => set("led", { ...p.led, [state]: `${ledKind}:${e.target.value.toUpperCase()}` })} />}
                  </div></div>
              </div>
              <div className="divide-y border-t pt-2">
                <p className="pt-2 text-sm font-medium">Ansiktet i alla lägen</p>
                <Toggle id="status_text" label="Statustext" hint="LYSSNAR, VÄNTA och SVARAR över ansiktet." checked={p.status_text ?? true} onChange={(v) => set("status_text", v)} />
                <Toggle id="listening_waves" label="Ljudvågor vid öronen" hint="Pulserande cirklar när mikrofonen spelar in." checked={p.listening_waves ?? true} onChange={(v) => set("listening_waves", v)} />
                <Toggle id="eyebrows" label="Ögonbryn" hint="Uttrycksstreck ovanför ögonen." checked={p.eyebrows ?? true} onChange={(v) => set("eyebrows", v)} />
                <Toggle id="cheeks" label="Kindprickar" hint="De två små färgprickarna bredvid munnen." checked={p.cheeks ?? true} onChange={(v) => set("cheeks", v)} />
              </div>
            </div>
          </div>
          <div className="space-y-2">
            <Label>Egna ansiktsbilder</Label>
            <p className="text-xs text-muted-foreground">Valfritt: en bild per känsla ersätter det ritade ansiktet (pratar-bilden visas utan rörlig mun). Bilden krymps till skärmens 320×240.</p>
            <div className="grid grid-cols-2 gap-2 sm:grid-cols-5">
              {FACE_KEYS.map((k) => (
                <div key={k} className="space-y-1 rounded-md border p-2 text-xs">
                  <div className="flex items-center justify-between gap-1"><span className="font-medium">{FACE_LABELS[k]}</span>
                    {faces[k] && <Button size="icon" variant="ghost" className="size-6" aria-label={`Ta bort bilden för ${FACE_LABELS[k]}`} onClick={() => removeFace(k)}><X className="size-3" /></Button>}</div>
                  <label className="flex aspect-[4/3] cursor-pointer items-center justify-center overflow-hidden rounded bg-black text-muted-foreground hover:opacity-80">
                    {faces[k] ? <img src={`data:image/jpeg;base64,${faces[k]}`} alt={`Bild för ${FACE_LABELS[k]}`} className="size-full object-contain" /> : <span className="flex items-center gap-1"><ImagePlus className="size-4" />Välj bild</span>}
                    <input type="file" accept="image/*" className="sr-only" aria-label={`Välj bild för ${FACE_LABELS[k]}`} onChange={(e) => { void pickFace(k, e.target.files?.[0]); e.target.value = ""; }} />
                  </label>
                </div>
              ))}
            </div>
          </div>
        </CardContent>
      </Card>

      <div className="grid gap-6 lg:grid-cols-2">
        <Card>
          <CardHeader><CardTitle>Lyssna och prata</CardTitle><CardDescription>Hur {shownName} väcks och vad som syns och hörs i samtal.</CardDescription></CardHeader>
          <CardContent className="divide-y">
            {typeof raw?.wake_model === "string"
              ? <WakeModels model={p.wake_model ?? ""} cutoff={p.wake_cutoff_milli ?? 0} disabled={busy} onModel={(v) => set("wake_model", v)} onCutoff={(v) => set("wake_cutoff_milli", v)} />
              : <p className="py-2 text-xs text-muted-foreground">{connected ? "Eget väckningsord per personlighet kräver firmware v112." : "Anslut roboten för att välja väckningsord."}</p>}
            {raw && p.wake_word === false && <p className="py-2 text-xs text-amber-700 dark:text-amber-400">Roboten lyssnar inte efter väckningsord just nu – slå på det under Robotinställningar.</p>}
            <Toggle id="listen_cue" label="Pip när den börjar lyssna" hint="Kort ljud när mikrofonen faktiskt är öppen." checked={p.listen_cue} onChange={(v) => set("listen_cue", v)} />
            <Toggle id="subtitles" label="Undertext på skärmen" hint="Svaret visas som text längst ner medan den pratar." checked={p.subtitles} onChange={(v) => set("subtitles", v)} />
            <Toggle id="nod_on_start" label="Nicka när samtalet startar" hint="En liten nick som kvittens. Kräver att motorerna är på." checked={p.nod_on_start} onChange={(v) => set("nod_on_start", v)} />
          </CardContent>
        </Card>
        <Card>
          <CardHeader><CardTitle>Vila</CardTitle><CardDescription>När {shownName} somnar efter ett samtal.</CardDescription></CardHeader>
          <CardContent className="space-y-4">
            <div className="grid gap-4 sm:grid-cols-2">
              <div className="space-y-2"><Label>Somnar efter</Label>
                <Select value={String(p.sleep_after_s)} onValueChange={(v) => set("sleep_after_s", Number(v))}>
                  <SelectTrigger><SelectValue /></SelectTrigger>
                  <SelectContent>{SLEEP_OPTIONS.map(([v, l]) => <SelectItem key={v} value={String(v)}>{l}</SelectItem>)}{!SLEEP_OPTIONS.some(([v]) => v === p.sleep_after_s) && <SelectItem value={String(p.sleep_after_s)}>{p.sleep_after_s} s</SelectItem>}</SelectContent>
                </Select></div>
              <div className="space-y-2"><Label>Skärmen släcks efter</Label>
                <Select value={String(p.screen_off_after_s)} disabled={!p.sleep_face} onValueChange={(v) => set("screen_off_after_s", Number(v))}>
                  <SelectTrigger><SelectValue /></SelectTrigger>
                  <SelectContent>{OFF_OPTIONS.map(([v, l]) => <SelectItem key={v} value={String(v)}>{l}</SelectItem>)}{!OFF_OPTIONS.some(([v]) => v === p.screen_off_after_s) && <SelectItem value={String(p.screen_off_after_s)}>{p.screen_off_after_s} s</SelectItem>}</SelectContent>
                </Select></div>
            </div>
            <Toggle id="sleep_face" label="Visa sovansikte" hint="Av: skärmen blir svart direkt när roboten somnar." checked={p.sleep_face} onChange={(v) => set("sleep_face", v)} />
          </CardContent>
        </Card>
      </div>
    </>}

    {raw && <Card className="border-dashed">
      <CardHeader><CardTitle>Robotinställningar</CardTitle><CardDescription>Gäller oavsett vilken personlighet roboten har.</CardDescription></CardHeader>
      <CardContent className="space-y-2">
        <div className="divide-y">
          {typeof raw.wake_word === "boolean" && <Toggle id="wake_word" label="Lyssna efter väckningsord" hint="Bara när roboten är tyst. Ljudet analyseras på roboten och skickas inte vidare förrän ordet hörts. Skärmtryck fungerar alltid." checked={p.wake_word ?? false} onChange={(v) => set("wake_word", v)} />}
          <Toggle id="touch_menu" label="Håll inne för meny" hint="Av: ett tryck startar samtalet direkt när fingret nuddar skärmen (snabbare), och menyn nås bara via Command Hub." checked={p.touch_menu} onChange={(v) => set("touch_menu", v)} />
        </div>
        <div className="grid gap-4 py-2 sm:grid-cols-2">
          <div className="space-y-2"><Label>Ljusstyrka vaken: {Math.round(p.awake_brightness / 2.55)} %</Label>
            <Slider min={10} max={255} step={5} value={[p.awake_brightness]} onValueChange={([v]) => set("awake_brightness", v ?? 127)} /></div>
          <div className="space-y-2"><Label>Ljusstyrka när den sover: {Math.round(p.sleep_brightness / 2.55)} %</Label>
            <Slider min={0} max={255} step={5} value={[p.sleep_brightness]} onValueChange={([v]) => set("sleep_brightness", v ?? 40)} /></div>
        </div>
        <details className="rounded-md border px-3 py-2 text-sm">
          <summary className="cursor-pointer font-medium">Avancerat</summary>
          <div className="divide-y">
            {typeof raw.wake_threshold_milli === "number" && <div className="space-y-2 py-3"><Label htmlFor="wake-threshold">Känslighet för ”Hi Stack Chan”</Label>
              <Select value={String(p.wake_threshold_milli ?? 585)} onValueChange={(v) => set("wake_threshold_milli", Number(v))}>
                <SelectTrigger id="wake-threshold" className="max-w-xs"><SelectValue /></SelectTrigger><SelectContent>
                  <SelectItem value="585">Standard (0,585)</SelectItem><SelectItem value="650">Försiktigare (0,650)</SelectItem><SelectItem value="700">Striktare (0,700)</SelectItem>
                  {![585, 650, 700].includes(p.wake_threshold_milli ?? 585) && <SelectItem value={String(p.wake_threshold_milli)}>Egen ({p.wake_threshold_milli})</SelectItem>}
                </SelectContent></Select>
              <p className="text-xs text-muted-foreground">Gäller bara det inbyggda ordet. Egna ord ställs in under Lyssna och prata.</p></div>}
            {typeof raw.wake_min_peak === "number" && <div className="space-y-2 py-3"><Label>Skydd mot svaga ljud vid väckning</Label>
              <Select value={String(p.wake_min_peak ?? 1500)} onValueChange={(v) => set("wake_min_peak", Number(v))}>
                <SelectTrigger className="max-w-xs"><SelectValue /></SelectTrigger><SelectContent>
                  <SelectItem value="750">Lättare att väcka</SelectItem><SelectItem value="1500">Balanserat</SelectItem><SelectItem value="2500">Starkare skydd</SelectItem>
                  {![750, 1500, 2500].includes(p.wake_min_peak ?? 1500) && <SelectItem value={String(p.wake_min_peak)}>Egen inställning</SelectItem>}
                </SelectContent></Select></div>}
            {typeof raw.start_backlog_speed === "number" && <div className="space-y-2 py-3"><Label htmlFor="backlog-speed">Tal inspelat under uppkoppling</Label>
              <Select value={String(p.start_backlog_speed ?? 4)} onValueChange={(v) => set("start_backlog_speed", Number(v))}>
                <SelectTrigger id="backlog-speed" className="max-w-xs"><SelectValue /></SelectTrigger><SelectContent>
                  <SelectItem value="1">1× – realtid (säkrast)</SelectItem><SelectItem value="2">2×</SelectItem><SelectItem value="4">4× – standard</SelectItem><SelectItem value="8">8× – snabbast</SelectItem>
                  {![1, 2, 4, 8].includes(p.start_backlog_speed ?? 4) && <SelectItem value={String(p.start_backlog_speed)}>Egen inställning</SelectItem>}
                </SelectContent></Select>
              <p className="text-xs text-muted-foreground">Det du säger medan roboten kopplar upp skickas ikapp. Om Gemini hör fel vid samtalsstart, välj ett lägre tempo.</p></div>}
            {typeof raw.google_search === "boolean" && <Toggle id="google_search" label="Googles sökning i stället för Tavily" hint="Snabbare sökningar, men kräver att Gemini-nyckeln har betalning aktiverad (gratisnivån stänger samtalet med quota-fel)." checked={p.google_search ?? false} onChange={(v) => set("google_search", v)} />}
            {typeof raw.live_resume === "boolean" && <Toggle id="live_resume" label="Återuppta samtal efter avbrott" hint="Ett avbrutet samtal kopplas upp igen med samma sammanhang, och långa samtal komprimeras i stället för att stoppas." checked={p.live_resume ?? true} onChange={(v) => set("live_resume", v)} />}
          </div>
        </details>
        <p className="pt-2 text-xs text-muted-foreground">Röst, språk och Gemini-modell finns under Inställningar. Svarstider mäts under Felsökning.</p>
      </CardContent>
    </Card>}

    {(dirty || lib.progress) && <div className="sticky bottom-0 z-20 flex flex-wrap items-center gap-3 rounded-lg border bg-background/95 p-3 shadow-lg backdrop-blur">
      <span className="text-sm">{lib.progress || (profileDirty && deviceDirty ? `Osparade ändringar i ${shownName} och robotinställningarna`
        : profileDirty ? `Osparade ändringar i ${shownName}` : "Osparade robotinställningar")}</span>
      <div className="ml-auto flex gap-2">
        <Button variant="ghost" disabled={busy} onClick={reload}><Undo2 />Ångra</Button>
        <Button disabled={busy} onClick={save}><Save />Spara{connected ? "" : " i webbläsaren"}</Button>
      </div>
    </div>}
  </div>;
}
