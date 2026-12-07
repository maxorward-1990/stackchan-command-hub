import { useEffect, useRef, useState } from "react";
import { toast } from "sonner";
import { Download, ImagePlus, Plus, RefreshCw, Send, Trash2, Upload, X } from "lucide-react";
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
import { differingParts, downloadProfile, notInBrowser, notOnRobot, pullProfile, readRobotProfile, robotProfileId, syncDecision, uploadProfile, type RobotProfileEntry, type RobotProfileList } from "@/lib/robot-profiles";
import type { RobotReactions } from "./ReactionsEditor";
import { useRobotConnection } from "./RobotConnection";

/**
 * Task 17: profiles as whole characters. Choosing a profile shows its prompts, reactions and look in the editors
 * on this page (nothing is sent yet); "Använd på roboten" sends what the editors show; saving a profile stores it.
 */
const ROBOT_COPY_FLAG = "sc.profiles.robot_copy_v1";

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
  /** v109: the robot's own profiles (SD card or flash); null = not read or older firmware. */
  const [robotList, setRobotList] = useState<RobotProfileList | null>(null);
  /** Profiles that differ between browser and robot with no way to tell which is newer: the owner picks. */
  const [conflicts, setConflicts] = useState<{ local: Profile; remote: Profile; entry: RobotProfileEntry; parts: string[] }[]>([]);
  const synced = useRef(false);
  const post = robot.profilesPost;
  const refreshRobot = () => robot.profiles()
    .then((l) => { const ok = l?.ok && Array.isArray(l.profiles) ? l : null; setRobotList(ok); return ok; })
    .catch(() => { setRobotList(null); return null; });
  const onRobot = (p: Profile, list = robotList) => list?.profiles.find((r) => r.id === robotProfileId(p.id));
  /** Stores profiles on the robot one by one (text, then only changed pictures). */
  const toRobot = async (list: Profile[], robotNow = robotList) => {
    for (const p of list) await uploadProfile(p, post, onRobot(p, robotNow), (d, t) => setProgress(`Sparar ${p.name} på roboten ${d}/${t}`));
    setProgress("");
    return refreshRobot();
  };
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
    if (!connection.connected) { setRobotList(null); setConflicts([]); synced.current = false; return; }
    void refreshRobot();
  }, [connection.connected]); // eslint-disable-line react-hooks/exhaustive-deps

  /** v109, once per browser: an empty robot gets all profiles from this browser (pictures included). */
  useEffect(() => {
    if (!robotList || robotList.profiles.length || readStored(ROBOT_COPY_FLAG) || busy || !profiles.length) return;
    writeStored(ROBOT_COPY_FLAG, "1");
    setBusy(true);
    toRobot(profiles.slice(0, robotList.max), robotList)
      .then(() => toast.success(`Dina profiler finns nu också på roboten (${robotList.storage === "sd" ? "SD-kortet" : "internminnet"}).`))
      .catch((e) => toast.error(`Kopieringen till roboten stoppade: ${(e as Error).message}`))
      .finally(() => { setBusy(false); setProgress(""); });
  }, [robotList]); // eslint-disable-line react-hooks/exhaustive-deps

  /**
   * 2026-12-05, once per connection: profiles on both sides are compared (text only, pictures by size); the newer
   * copy wins either way, so the editors show what the robot runs and a stale browser never overwrites the robot.
   */
  useEffect(() => {
    if (!robotList || synced.current || busy || !robotList.profiles.length) return;
    synced.current = true;
    void syncWithRobot(robotList);
  }, [robotList, busy]); // eslint-disable-line react-hooks/exhaustive-deps

  useEffect(() => {
    if (!connection.connected || promptsRead) return;
    robot.prompts().then((p) => { setSys(migrateLanguagePrompt(p.system_prompt ?? "")); setPersona(p.persona_prompt ?? ""); setPromptsRead(true); }).catch(() => {});
  }, [connection.connected, promptsRead]);

  const syncWithRobot = async (list: RobotProfileList) => {
    setBusy(true);
    try {
      let next = profiles;
      const pushes: Profile[] = [], pulled: Profile[] = [], found: typeof conflicts = [];
      for (const entry of list.profiles) {
        const local = next.find((p) => robotProfileId(p.id) === entry.id);
        if (!local) continue;
        setProgress(`Jämför ${entry.name} med roboten`);
        const remote = await readRobotProfile(entry, post);
        if (!remote) continue;
        const d = syncDecision(local, remote, entry.faces);
        if (d === "push") pushes.push(local);
        else if (d === "conflict") found.push({ local, remote, entry, parts: differingParts(local, remote, entry.faces) });
        else if (d === "pull") {
          setProgress(`Hämtar ${entry.name} från roboten`);
          const p = await pullProfile(local, remote, entry, post);
          next = next.map((x) => (x.id === local.id ? p : x));
          pulled.push(p);
        }
      }
      if (pulled.length) {
        store(next);
        const shown = pulled.find((p) => p.id === selected);
        if (shown) choose(shown);
      }
      if (pushes.length) await toRobot(pushes, list);
      setConflicts(found);
      const names = (ps: Profile[]) => ps.map((p) => p.name).join(", ");
      if (pulled.length) toast.success(`Nyare på roboten, uppdaterat här: ${names(pulled)}`);
      if (pushes.length) toast.success(`Nyare här, sparat på roboten: ${names(pushes)}`);
    } catch (e) { toast.error(`Synken med roboten stoppade: ${(e as Error).message}`); }
    finally { setBusy(false); setProgress(""); }
  };
  /** Settles a conflict: the chosen copy gets a new stamp and is stored on both sides. */
  const resolve = async (c: (typeof conflicts)[number], keep: "robot" | "browser") => {
    setBusy(true);
    try {
      const chosen = keep === "robot" ? await pullProfile(c.local, c.remote, c.entry, post) : c.local;
      const p: Profile = { ...chosen, updated: Date.now() };
      store(normalizeProfiles(stored).map((x) => (x.id === p.id ? p : x)));
      await toRobot([p]);
      if (p.id === selected) choose(p);
      setConflicts((all) => all.filter((x) => x.entry.id !== c.entry.id));
      toast.success(`${p.name}: ${keep === "robot" ? "robotens" : "webbläsarens"} version gäller nu på båda ställena.`);
    } catch (e) { toast.error((e as Error).message); } finally { setBusy(false); setProgress(""); }
  };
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
  /** Also on the robot when it keeps profiles (v109); the browser copy is saved either way. */
  const alsoOnRobot = async (p: Profile, what: string) => {
    if (!robotList) { toast.success(`${what} i webbläsaren`); return; }
    setBusy(true);
    try { await toRobot([p]); toast.success(`${what} i webbläsaren och på roboten`); }
    catch (e) { toast.error(`${what} i webbläsaren, men inte på roboten: ${(e as Error).message}`); }
    finally { setBusy(false); setProgress(""); }
  };
  const saveAsNew = () => {
    const p: Profile = { id: crypto.randomUUID(), name: newName.trim(), ...snapshot(), updated: Date.now() };
    store([...profiles, p]); setSelected(p.id); setNewName("");
    void alsoOnRobot(p, `Profilen ${p.name} sparad`);
  };
  const update = () => {
    if (!current) return;
    const p: Profile = { id: current.id, name: current.name, ...snapshot(), updated: Date.now() };
    store(profiles.map((x) => (x.id === current.id ? p : x)));
    void alsoOnRobot(p, `Profilen ${current.name} uppdaterad`);
  };
  const remove = async (p: Profile) => {
    store(profiles.filter((x) => x.id !== p.id)); if (p.id === selected) setSelected(null);
    if (!onRobot(p)) return;
    try { await post({ action: "delete", id: robotProfileId(p.id) }); await refreshRobot(); toast.success(`${p.name} borttagen, även från roboten`); }
    catch (e) { toast.error(`${p.name} finns kvar på roboten: ${(e as Error).message}`); }
  };
  /** Switches the robot to one of its stored profiles, as the touch menu does. */
  const applyOnRobot = (id: string, name: string) => connection.requestConnection(async () => {
    setBusy(true);
    try {
      await post({ action: "apply", id });
      await refreshRobot();
      const local = profiles.find((p) => robotProfileId(p.id) === id);
      if (local) choose(local);
      toast.success(`${name} används nu – instruktionerna gäller från nästa samtal.`);
    } catch (e) { toast.error((e as Error).message); } finally { setBusy(false); }
  });
  const fetchFromRobot = async () => {
    if (!robotList) return;
    setBusy(true);
    try {
      const got: Profile[] = [];
      for (const r of notInBrowser(profiles, robotList)) {
        setProgress(`Hämtar ${r.name}`);
        const p = await downloadProfile(r, post);
        if (p) got.push(p);
      }
      store([...profiles, ...got]);
      toast.success(`${got.length} profil(er) hämtade från roboten`);
    } catch (e) { toast.error((e as Error).message); } finally { setBusy(false); setProgress(""); }
  };
  const send = () => connection.requestConnection(async () => {
    setBusy(true);
    try {
      // v109: a chosen profile is saved (browser + robot) and switched on the robot, like the touch menu does.
      const list = robotList ?? await refreshRobot();
      if (current && list) {
        const p: Profile = { id: current.id, name: current.name, ...snapshot(), updated: Date.now() };
        store(profiles.map((x) => (x.id === p.id ? p : x)));
        await toRobot([p], list);
        await post({ action: "apply", id: robotProfileId(p.id) });
        await refreshRobot();
        toast.success(`${p.name} sparad och används nu på roboten – instruktionerna gäller från nästa samtal.`);
        return;
      }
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
      <CardDescription>En profil är en hel karaktär: instruktioner, reaktioner i samtal och utseende (ögon, lampor, sovskärm, ansiktsdetaljer, egna ansiktsbilder, undertext, ljudsignal, nick, handstyrning och tider för vila). Profilen bestämmer också vilket väckningsord som gäller (firmware v112, egen modell eller "Hi Stack Chan"); väckning på/av, pekmeny, ljusstyrka och starttempo hör till roboten och ändras inte av en profil. Profilerna sparas i webbläsaren och (firmware v109) på roboten, så att du kan byta i pekmenyn (sidan Profiler) eller med rösten: "byt till Michael".</CardDescription></CardHeader>
    <CardContent className="space-y-4">
      {robotList && <div className="space-y-2 rounded-md border p-3 text-sm">
        <div>På roboten ({robotList.storage === "sd" ? "SD-kortet" : "internminnet, inget SD-kort"}, {robotList.profiles.length} av {robotList.max}). Tryck för att byta:</div>
        <div className="flex flex-wrap gap-2">
          {robotList.profiles.map((r) => <Button key={r.id} size="sm" disabled={busy} variant={r.id === robotList.active ? "default" : "outline"} aria-pressed={r.id === robotList.active} onClick={() => applyOnRobot(r.id, r.name)}>{r.name}{r.id === robotList.active ? " (aktiv)" : ""}</Button>)}
          {!robotList.profiles.length && <span className="text-muted-foreground">Inga profiler än.</span>}
        </div>
        <div className="flex flex-wrap gap-2">
          {notOnRobot(profiles, robotList).length > 0 && <Button size="sm" variant="outline" disabled={busy} onClick={() => { setBusy(true); toRobot(notOnRobot(profiles, robotList)).then(() => toast.success("Profilerna sparade på roboten")).catch((e) => toast.error((e as Error).message)).finally(() => { setBusy(false); setProgress(""); }); }}>
            <Upload />Spara {notOnRobot(profiles, robotList).map((p) => p.name).join(", ")} på roboten</Button>}
          {notInBrowser(profiles, robotList).length > 0 && <Button size="sm" variant="outline" disabled={busy} onClick={() => void fetchFromRobot()}>
            <Download />Hämta {notInBrowser(profiles, robotList).map((r) => r.name).join(", ")} från roboten</Button>}
        </div>
      </div>}
      {conflicts.map((c) => <div key={c.entry.id} className="space-y-2 rounded-md border border-amber-500 p-3 text-sm">
        <div><b>{c.local.name}</b> skiljer sig mellan webbläsaren och roboten ({c.parts.join(", ")}), och det går inte att se vilken som är nyast. Vilken ska gälla?</div>
        <div className="flex flex-wrap gap-2">
          <Button size="sm" disabled={busy} onClick={() => void resolve(c, "robot")}><Download />Robotens version</Button>
          <Button size="sm" variant="outline" disabled={busy} onClick={() => void resolve(c, "browser")}><Upload />Webbläsarens version</Button>
        </div>
      </div>)}
      {fromPreview.length > 0 && <div className="flex flex-wrap items-center gap-2 rounded-md border p-3 text-sm">
        <span>Profiler som bara finns i preview-versionen: {fromPreview.map((p) => p.name).join(", ")}.</span>
        <Button size="sm" variant="outline" onClick={() => { store([...profiles, ...fromPreview]); toast.success(`${fromPreview.length} profil(er) hämtade från preview`); }}>
          <Plus />Hämta till den här hubben</Button></div>}
      <div className="flex flex-wrap gap-2" role="group" aria-label="Profiler">
        {profiles.map((p) => (
          <div key={p.id} className={`flex items-center rounded-md border ${p.id === selected ? "border-primary bg-secondary" : ""}`}>
            <Button size="sm" variant="ghost" aria-pressed={p.id === selected} onClick={() => choose(p)}>{p.name}</Button>
            <Button size="icon" variant="ghost" className="size-8" aria-label={`Ta bort ${p.name}`} onClick={() => void remove(p)}><Trash2 className="size-3.5" /></Button>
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
