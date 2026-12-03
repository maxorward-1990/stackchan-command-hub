import { useEffect, useState } from "react";
import { toast } from "sonner";
import { ImagePlus, Plus, RefreshCw, Send, Trash2, X } from "lucide-react";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { Label } from "@/components/ui/label";
import { Textarea } from "@/components/ui/textarea";
import { useLocal } from "@/lib/use-local";
import { robot } from "@/lib/gemini-robot";
import { IS_PREVIEW, readPreviewStored, readStored, writeStored } from "@/lib/app-storage";
import { DEFAULT_PROFILES, SHORT_ANSWERS_FLAG, shortAnswersForDefaults, isPromptOnly, migrateLanguagePrompt, normalizeProfiles, profilesMissingFrom, type Profile, type ProfileLook } from "@/lib/personality-profiles";
import { FACE_KEYS, FACE_LABELS, FACE_MAX_BASE64, sendFaces, type FaceKey, type ProfileFaces } from "@/lib/face-images";
import { fitJpeg } from "@/lib/jpeg-fit";
import type { RobotReactions } from "./ReactionsEditor";
import { useRobotConnection } from "./RobotConnection";

/**
 * Task 17: profiles as whole characters. Choosing a profile shows its prompts, reactions and look in the editors
 * on this page (nothing is sent yet); "Använd på roboten" sends what the editors show; saving a profile stores it.
 */
export function PersonalityProfiles({ reactions, currentLook, previewLook, sendLook }: {
  reactions: RobotReactions;
  /** The look shown on the page, or undefined while the robot's personality is not read. */
  currentLook: () => ProfileLook | undefined;
  previewLook: (look: ProfileLook) => void;
  /** Saves the shown look on the robot (device settings untouched). */
  sendLook: () => Promise<void>;
}) {
  const connection = useRobotConnection();
  const [stored, setStored] = useLocal<Profile[]>("sc.profiles", DEFAULT_PROFILES);
  const profiles = normalizeProfiles(stored);
  const [selected, setSelected] = useState<string | null>(null);
  const [sys, setSys] = useState("");
  const [persona, setPersona] = useState("");
  const [newName, setNewName] = useState("");
  const [busy, setBusy] = useState(false);
  const [promptsRead, setPromptsRead] = useState(false);
  const [faces, setFaces] = useState<ProfileFaces>({});
  const [progress, setProgress] = useState("");
  const current = profiles.find((p) => p.id === selected);
  /** Main hub only: profiles saved in the preview hub (separate storage) that are not here yet. */
  const fromPreview = (() => {
    if (IS_PREVIEW) return [];
    try { return profilesMissingFrom(profiles, JSON.parse(readPreviewStored("sc.profiles") ?? "null")); } catch { return []; }
  })();

  /** Task 20: once per browser, the saved built-in profiles get the short-answer rules (own characters never). */
  useEffect(() => {
    if (readStored(SHORT_ANSWERS_FLAG)) return;
    setStored(shortAnswersForDefaults(normalizeProfiles(stored), readStored("sc.profiles.short_answers_v1") === "1"));
    writeStored(SHORT_ANSWERS_FLAG, "1");
  }, []); // eslint-disable-line react-hooks/exhaustive-deps

  useEffect(() => {
    if (!connection.connected || promptsRead) return;
    robot.prompts().then((p) => { setSys(migrateLanguagePrompt(p.system_prompt ?? "")); setPersona(p.persona_prompt ?? ""); setPromptsRead(true); }).catch(() => {});
  }, [connection.connected, promptsRead]);

  const choose = (p: Profile) => {
    setSelected(p.id); setSys(p.system); setPersona(p.persona); setFaces(p.faces ?? {});
    if (p.reactions) reactions.setTable(p.reactions);
    if (p.look) previewLook(p.look);
  };
  /** Prompts + reactions + look as shown now; reactions/look only when they were read from the robot. */
  const snapshot = (): Omit<Profile, "id" | "name"> => {
    const look = currentLook();
    return { system: sys, persona, ...(reactions.loaded ? { reactions: reactions.table } : {}), ...(look ? { look } : {}), ...(Object.keys(faces).length ? { faces } : {}) };
  };
  /** localStorage holds ~5 MB; writes that do not fit are dropped silently, so warn before that happens. */
  const store = (next: Profile[]) => {
    setStored(next);
    if (JSON.stringify(next).length > 4_000_000) toast.warning("Profilerna tar nästan all plats i webbläsaren – ta bort några bilder eller profiler, annars sparas inte nästa ändring.");
  };
  const pickFace = async (key: FaceKey, file: File | undefined) => {
    if (!file) return;
    try { const b64 = await fitJpeg(file, FACE_MAX_BASE64); setFaces((f) => ({ ...f, [key]: b64 })); }
    catch (e) { toast.error((e as Error).message); }
  };
  const removeFace = (key: FaceKey) => setFaces((f) => { const n = { ...f }; delete n[key]; return n; });
  const saveAsNew = () => {
    const p: Profile = { id: crypto.randomUUID(), name: newName.trim(), ...snapshot() };
    store([...profiles, p]); setSelected(p.id); setNewName("");
    toast.success(`Profilen ${p.name} sparad i webbläsaren`);
  };
  const update = () => {
    if (!current) return;
    store(profiles.map((p) => (p.id === current.id ? { id: p.id, name: p.name, ...snapshot() } : p)));
    toast.success(`Profilen ${current.name} uppdaterad`);
  };
  const send = () => connection.requestConnection(async () => {
    setBusy(true);
    try {
      await robot.savePrompts(sys, persona);
      if (reactions.loaded) await reactions.send(reactions.table);
      await sendLook();
      // A chosen profile sets the robot's pictures exactly (also none); without a profile only shown pictures are sent.
      let facesNote = "";
      if (current || Object.keys(faces).length) {
        const status = await robot.faces().catch(() => null);
        if (!status?.ok) facesNote = Object.keys(faces).length ? " Egna ansiktsbilder kräver firmware v103 – de skickades inte." : "";
        else await sendFaces(faces, status.faces ?? [], robot.facesPost, (d, t) => setProgress(`Skickar ansiktsbilder ${d}/${t}`));
      }
      toast.success((current ? `${current.name} används nu – gäller från nästa samtal.` : "Skickat till roboten – gäller från nästa samtal.") + facesNote);
    } catch (e) { toast.error((e as Error).message); } finally { setBusy(false); setProgress(""); }
  });
  const missing = !connection.connected ? "" : !currentLook() ? "Utseendet är inte hämtat ännu." : reactions.loaded === false ? "Reaktioner kräver firmware v92." : "";

  return <Card>
    <CardHeader><CardTitle>Profiler</CardTitle>
      <CardDescription>En profil är en hel karaktär: instruktioner, reaktioner i samtal och utseende (ögon, lampor, sovskärm, ansiktsdetaljer, egna ansiktsbilder, undertext, ljudsignal, nick, handstyrning och tider för vila). Väckningsord, pekmeny, ljusstyrka och starttempo hör till roboten och ändras inte av en profil. Profilerna sparas i webbläsaren.</CardDescription></CardHeader>
    <CardContent className="space-y-4">
      {fromPreview.length > 0 && <div className="flex flex-wrap items-center gap-2 rounded-md border p-3 text-sm">
        <span>Profiler som bara finns i preview-versionen: {fromPreview.map((p) => p.name).join(", ")}.</span>
        <Button size="sm" variant="outline" onClick={() => { store([...profiles, ...fromPreview]); toast.success(`${fromPreview.length} profil(er) hämtade från preview`); }}>
          <Plus />Hämta till den här hubben</Button></div>}
      <div className="flex flex-wrap gap-2" role="group" aria-label="Profiler">
        {profiles.map((p) => (
          <div key={p.id} className={`flex items-center rounded-md border ${p.id === selected ? "border-primary bg-secondary" : ""}`}>
            <Button size="sm" variant="ghost" aria-pressed={p.id === selected} onClick={() => choose(p)}>{p.name}</Button>
            <Button size="icon" variant="ghost" className="size-8" aria-label={`Ta bort ${p.name}`} onClick={() => { store(profiles.filter((x) => x.id !== p.id)); if (p.id === selected) setSelected(null); }}><Trash2 className="size-3.5" /></Button>
          </div>
        ))}
      </div>
      {current && isPromptOnly(current) && <p className="text-sm text-amber-700 dark:text-amber-400">{current.name} har bara instruktioner. Reaktionerna och utseendet nedan är robotens nuvarande – tryck "Uppdatera profilen" så sparas de i profilen.</p>}
      {current && !isPromptOnly(current) && <p className="text-sm text-muted-foreground">{current.name} visas nedan (reaktioner och utseende också). Inget är skickat än.</p>}
      <div className="grid gap-3 md:grid-cols-2">
        <div className="space-y-1"><Label htmlFor="profile-system">Instruktioner</Label><Textarea id="profile-system" rows={5} value={sys} onChange={(e) => setSys(e.target.value)} /></div>
        <div className="space-y-1"><Label htmlFor="profile-persona">Personlighet / stil</Label><Textarea id="profile-persona" rows={5} value={persona} onChange={(e) => setPersona(e.target.value)} /></div>
      </div>
      <div className="space-y-2">
        <Label>Egna ansiktsbilder</Label>
        <p className="text-xs text-muted-foreground">Välj en bild för en känsla så visar roboten den i stället för det ritade ansiktet (pratar-bilden visas utan rörlig mun). Bilden krymps till skärmens 320×240. Känslor utan bild får det vanliga ansiktet. Kräver firmware v103.</p>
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
      <div className="flex flex-wrap items-center gap-2">
        <Button disabled={busy} onClick={send}><Send />{current ? `Använd ${current.name} på roboten` : "Skicka till roboten"}</Button>
        {current && <Button variant="outline" disabled={busy} onClick={update}><RefreshCw />Uppdatera profilen</Button>}
        <Input className="w-48" value={newName} onChange={(e) => setNewName(e.target.value)} placeholder="Namn på ny profil" aria-label="Namn på ny profil" />
        <Button variant="outline" disabled={!newName.trim()} onClick={saveAsNew}><Plus />Spara som ny profil</Button>
      </div>
      <p className="text-xs text-muted-foreground">Skickar instruktionerna, reaktionstabellen, utseendet och ansiktsbilderna som de ser ut på sidan just nu (en vald profils bilder ersätter robotens). Gäller från nästa samtal. {progress || missing}</p>
    </CardContent>
  </Card>;
}
