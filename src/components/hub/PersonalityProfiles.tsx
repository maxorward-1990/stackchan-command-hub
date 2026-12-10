import { useEffect, useRef, useState } from "react";
import { toast } from "sonner";
import { Check, Download, Plus, Trash2, Upload } from "lucide-react";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { Label } from "@/components/ui/label";
import { useLocal } from "@/lib/use-local";
import { robot } from "@/lib/gemini-robot";
import { IS_PREVIEW, readPreviewStored, readStored, writeStored } from "@/lib/app-storage";
import { DEFAULT_PROFILES, SHORT_ANSWERS_FLAG, shortAnswersForDefaults, normalizeProfiles, profilesMissingFrom, type Profile } from "@/lib/personality-profiles";
import { differingParts, downloadProfile, notInBrowser, notOnRobot, pendingDeletes, pullProfile, readRobotProfile, robotFull, robotProfileId, syncDecision, uploadProfile, type RobotProfileEntry, type RobotProfileList } from "@/lib/robot-profiles";
import { activeProfile, characterSummary, wakePhrase } from "@/lib/personality-page";
import { useRobotConnection } from "./RobotConnection";

/**
 * Task 17 / 2026-12-10: personalities (profiles) are whole characters, kept in the browser and (v109) on the robot.
 * This hook owns the list and its sync with the robot; the Personlighet page edits the robot's active one.
 */
const ROBOT_COPY_FLAG = "sc.profiles.robot_copy_v1";
type Conflict = { local: Profile; remote: Profile; entry: RobotProfileEntry; parts: string[] };
export type ProfileLibrary = ReturnType<typeof useProfileLibrary>;

export function useProfileLibrary({ onPulled }: { onPulled: (p: Profile) => void }) {
  const connection = useRobotConnection();
  const [stored, setStored] = useLocal<Profile[]>("sc.profiles", DEFAULT_PROFILES);
  /** Robot ids of personalities removed here while the robot could not be told (deleted at the next sync). */
  const [deleted, setDeleted] = useLocal<string[]>("sc.profiles.deleted", []);
  const profiles = normalizeProfiles(stored);
  const [busy, setBusy] = useState(false);
  const [progress, setProgress] = useState("");
  /** v109: the robot's own profiles; null = not read (yet) or older firmware. `listRead` tells which. */
  const [robotList, setRobotList] = useState<RobotProfileList | null>(null);
  const [listRead, setListRead] = useState(false);
  const [conflicts, setConflicts] = useState<Conflict[]>([]);
  const synced = useRef(false);
  const post = robot.profilesPost;
  const refreshRobot = () => robot.profiles()
    .then((l) => { const ok = l?.ok && Array.isArray(l.profiles) ? l : null; setRobotList(ok); return ok; })
    .catch(() => { setRobotList(null); return null; })
    .finally(() => setListRead(true));
  const onRobot = (p: Profile, list = robotList) => list?.profiles.find((r) => r.id === robotProfileId(p.id));
  /** localStorage holds ~5 MB; writes that do not fit are dropped silently, so warn before that happens. */
  const store = (next: Profile[]) => {
    setStored(next);
    if (JSON.stringify(next).length > 4_000_000) toast.warning("Personligheterna tar nästan all plats i webbläsaren – ta bort några bilder eller personligheter, annars sparas inte nästa ändring.");
  };
  /** Stores profiles on the robot one by one (text, then only changed pictures). */
  const toRobot = async (list: Profile[], robotNow = robotList) => {
    for (const p of list) await uploadProfile(p, post, onRobot(p, robotNow), (d, t) => setProgress(`Sparar ${p.name} på roboten ${d}/${t}`));
    setProgress("");
    return refreshRobot();
  };
  const active = activeProfile(profiles, robotList?.active ?? undefined, robotProfileId);

  /** Task 20: once per browser, the saved built-in profiles get the short-answer rules (own characters never). */
  useEffect(() => {
    if (readStored(SHORT_ANSWERS_FLAG)) return;
    setStored(shortAnswersForDefaults(normalizeProfiles(stored), readStored("sc.profiles.short_answers_v1") === "1"));
    writeStored(SHORT_ANSWERS_FLAG, "1");
  }, []); // eslint-disable-line react-hooks/exhaustive-deps

  useEffect(() => {
    if (!connection.connected) { setRobotList(null); setListRead(false); setConflicts([]); synced.current = false; return; }
    void refreshRobot();
  }, [connection.connected]); // eslint-disable-line react-hooks/exhaustive-deps

  /** v109, once per browser: an empty robot gets all profiles from this browser (pictures included). */
  useEffect(() => {
    if (!robotList || robotList.profiles.length || readStored(ROBOT_COPY_FLAG) || busy || !profiles.length) return;
    writeStored(ROBOT_COPY_FLAG, "1");
    setBusy(true);
    toRobot(profiles.slice(0, robotList.max), robotList)
      .then(() => toast.success(`Dina personligheter finns nu också på roboten (${robotList.storage === "sd" ? "SD-kortet" : "internminnet"}).`))
      .catch((e) => toast.error(`Kopieringen till roboten stoppade: ${(e as Error).message}`))
      .finally(() => { setBusy(false); setProgress(""); });
  }, [robotList]); // eslint-disable-line react-hooks/exhaustive-deps

  /**
   * Once per connection: personalities on the robot that this browser lacks are fetched, and those on both sides
   * are compared; the newer copy wins either way, so a stale browser never overwrites the robot.
   */
  useEffect(() => {
    if (!robotList || synced.current || busy || !robotList.profiles.length) return;
    synced.current = true;
    void syncWithRobot(robotList);
  }, [robotList, busy]); // eslint-disable-line react-hooks/exhaustive-deps

  const syncWithRobot = async (list: RobotProfileList) => {
    setBusy(true);
    try {
      let next = profiles;
      const pushes: Profile[] = [], pulled: Profile[] = [], found: Conflict[] = [];
      if (deleted.length) {
        const { remove: gone, keep } = pendingDeletes(deleted, list);
        for (const r of gone) { setProgress(`Tar bort ${r.name} från roboten`); await post({ action: "delete", id: r.id }); }
        setDeleted(keep);
        if (gone.length) {
          list = (await refreshRobot()) ?? list;
          toast.success(`Borttagen från roboten också: ${gone.map((r) => r.name).join(", ")}`);
        }
      }
      for (const r of notInBrowser(next, list)) {
        setProgress(`Hämtar ${r.name} från roboten`);
        const p = await downloadProfile(r, post);
        if (p) { next = [...next, p]; pulled.push(p); }
      }
      for (const entry of list.profiles) {
        const local = next.find((p) => robotProfileId(p.id) === entry.id);
        if (!local || pulled.includes(local)) continue;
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
      if (pulled.length) { store(next); pulled.forEach(onPulled); }
      if (pushes.length) await toRobot(pushes, list);
      setConflicts(found);
      const names = (ps: Profile[]) => ps.map((p) => p.name).join(", ");
      if (pushes.length) toast.success(`Nyare här, sparat på roboten: ${names(pushes)}`);
    } catch (e) { toast.error(`Synken med roboten stoppade: ${(e as Error).message}`); }
    finally { setBusy(false); setProgress(""); }
  };
  /** Settles a conflict: the chosen copy gets a new stamp and is stored on both sides. */
  const resolve = async (c: Conflict, keep: "robot" | "browser") => {
    setBusy(true);
    try {
      const chosen = keep === "robot" ? await pullProfile(c.local, c.remote, c.entry, post) : c.local;
      const p: Profile = { ...chosen, updated: Date.now() };
      store(normalizeProfiles(stored).map((x) => (x.id === p.id ? p : x)));
      await toRobot([p]);
      onPulled(p);
      setConflicts((all) => all.filter((x) => x.entry.id !== c.entry.id));
      toast.success(`${p.name}: ${keep === "robot" ? "robotens" : "webbläsarens"} version gäller nu på båda ställena.`);
    } catch (e) { toast.error((e as Error).message); } finally { setBusy(false); setProgress(""); }
  };
  /** Saves one personality in the browser and, when the robot keeps personalities, on the robot. */
  const save = async (p: Profile, list = robotList) => {
    store(profiles.some((x) => x.id === p.id) ? profiles.map((x) => (x.id === p.id ? p : x)) : [...profiles, p]);
    if (list) await toRobot([p], list);
  };
  /** Makes a stored personality the robot's active one (same as the touch menu). */
  const apply = async (p: Profile) => {
    const list = robotList ?? await refreshRobot();
    if (!list) throw new Error("Roboten kan inte byta personlighet själv – flasha firmware v109 eller senare.");
    if (!onRobot(p, list)) await toRobot([p], list);
    await post({ action: "apply", id: robotProfileId(p.id) });
    await refreshRobot();
  };
  const remove = async (p: Profile) => {
    store(profiles.filter((x) => x.id !== p.id));
    const later = () => setDeleted([...deleted.filter((id) => id !== robotProfileId(p.id)), robotProfileId(p.id)]);
    if (!robotList) { later(); return; }  // not connected (or not read yet): the next sync removes the robot's copy
    if (!onRobot(p)) return;
    try { await post({ action: "delete", id: robotProfileId(p.id) }); await refreshRobot(); }
    catch (e) { later(); toast.error(`${p.name} finns kvar på roboten: ${(e as Error).message}`); }
  };
  /** Main hub only: personalities saved in the preview hub (separate storage) that are not here yet. */
  const fromPreview = (() => {
    if (IS_PREVIEW) return [];
    try { return profilesMissingFrom(profiles, JSON.parse(readPreviewStored("sc.profiles") ?? "null")); } catch { return []; }
  })();
  const pushMissing = () => {
    if (!robotList) return;
    setBusy(true);
    toRobot(notOnRobot(profiles, robotList)).then(() => toast.success("Personligheterna sparade på roboten"))
      .catch((e) => toast.error((e as Error).message)).finally(() => { setBusy(false); setProgress(""); });
  };
  /** True when the robot has no place left for `p` (12 personalities, `p` not among them). */
  const full = (p: Profile) => robotFull(p, robotList);
  return { profiles, robotList, listRead, active, busy, setBusy, progress, setProgress, conflicts, fromPreview,
    store, save, apply, remove, resolve, pushMissing, refreshRobot, full };
}

/** The cards at the top: who the robot is now, switch with one click, create a new one. */
export function ProfileCards({ lib, editingId, connected, onSwitch, onCreate }: {
  lib: ProfileLibrary; editingId: string | null; connected: boolean;
  onSwitch: (p: Profile) => void; onCreate: (name: string, blank: boolean) => void;
}) {
  const [creating, setCreating] = useState(false);
  const [name, setName] = useState("");
  const [blank, setBlank] = useState(false);
  const editing = lib.profiles.find((p) => p.id === editingId);
  const missingOnRobot = lib.robotList ? notOnRobot(lib.profiles, lib.robotList) : [];
  const remove = (p: Profile) => {
    if (!window.confirm(`Ta bort ${p.name}? Den försvinner från webbläsaren${connected ? " och roboten" : ""}.`)) return;
    void lib.remove(p).then(() => toast.success(`${p.name} borttagen`));
  };
  const create = () => {
    if (!name.trim()) return;
    onCreate(name.trim(), blank);
    setCreating(false); setName(""); setBlank(false);
  };

  return <section className="space-y-4" aria-label="Personligheter">
    {lib.conflicts.map((c) => <div key={c.entry.id} className="space-y-2 rounded-md border border-amber-500 p-3 text-sm">
      <div><b>{c.local.name}</b> skiljer sig mellan webbläsaren och roboten ({c.parts.join(", ")}), och det går inte att se vilken som är nyast. Vilken ska gälla?</div>
      <div className="flex flex-wrap gap-2">
        <Button size="sm" disabled={lib.busy} onClick={() => void lib.resolve(c, "robot")}><Download />Robotens version</Button>
        <Button size="sm" variant="outline" disabled={lib.busy} onClick={() => void lib.resolve(c, "browser")}><Upload />Webbläsarens version</Button>
      </div>
    </div>)}
    {lib.fromPreview.length > 0 && <div className="flex flex-wrap items-center gap-2 rounded-md border p-3 text-sm">
      <span>Personligheter som bara finns i preview-versionen: {lib.fromPreview.map((p) => p.name).join(", ")}.</span>
      <Button size="sm" variant="outline" onClick={() => { lib.store([...lib.profiles, ...lib.fromPreview]); toast.success(`${lib.fromPreview.length} hämtade från preview`); }}>
        <Plus />Hämta hit</Button></div>}
    {missingOnRobot.length > 0 && <div className="flex flex-wrap items-center gap-2 rounded-md border p-3 text-sm">
      <span>Finns inte på roboten än (kan inte väljas i robotens meny): {missingOnRobot.map((p) => p.name).join(", ")}.</span>
      <Button size="sm" variant="outline" disabled={lib.busy} onClick={lib.pushMissing}><Upload />Spara på roboten</Button></div>}

    <div className="grid gap-3 sm:grid-cols-2 xl:grid-cols-3">
      {lib.profiles.map((p) => {
        const isActive = connected && lib.active?.id === p.id;
        const isEditing = p.id === editingId;
        const face = p.faces?.neutral;
        return <div key={p.id} className={`group relative flex gap-3 rounded-lg border p-3 transition-colors ${isEditing ? "border-primary bg-primary/5" : "hover:bg-muted/50"}`}>
          {face
            ? <img src={`data:image/jpeg;base64,${face}`} alt="" className="h-14 w-[4.7rem] shrink-0 rounded bg-black object-contain" />
            : <div className="flex h-14 w-[4.7rem] shrink-0 items-center justify-center rounded bg-black text-lg text-sky-300" aria-hidden>● ●</div>}
          <div className="min-w-0 flex-1 space-y-1">
            <div className="flex items-center gap-2">
              <span className="truncate font-medium">{p.name}</span>
              {isActive && <span className="inline-flex items-center gap-1 rounded-full bg-primary px-2 py-0.5 text-[11px] font-medium text-primary-foreground"><Check className="size-3" />Aktiv nu</span>}
            </div>
            <p className="line-clamp-2 text-xs text-muted-foreground">{characterSummary(p.persona, 140)}</p>
            <p className="text-[11px] text-muted-foreground">Väcks med ”{wakePhrase(p.look)}”</p>
            {!isEditing && <Button size="sm" variant="outline" className="mt-1 h-7" disabled={lib.busy} onClick={() => onSwitch(p)}>
              {connected ? "Byt till" : "Redigera"}</Button>}
          </div>
          {!isActive && <Button size="icon" variant="ghost" className="absolute right-1 top-1 size-7 opacity-60 hover:opacity-100" aria-label={`Ta bort ${p.name}`} disabled={lib.busy} onClick={() => remove(p)}><Trash2 className="size-3.5" /></Button>}
        </div>;
      })}
      {!creating && <button type="button" className="flex min-h-[5.5rem] items-center justify-center gap-2 rounded-lg border border-dashed p-3 text-sm text-muted-foreground hover:bg-muted/50" onClick={() => setCreating(true)}>
        <Plus className="size-4" />Ny personlighet</button>}
      {creating && <div className="space-y-2 rounded-lg border border-dashed p-3 text-sm">
        <Label htmlFor="new-profile">Namn</Label>
        <Input id="new-profile" autoFocus value={name} onChange={(e) => setName(e.target.value)} onKeyDown={(e) => e.key === "Enter" && create()} placeholder="t.ex. Kvällsläge" />
        <div className="space-y-1" role="radiogroup" aria-label="Utgå från">
          <label className="flex items-center gap-2"><input type="radio" checked={!blank} onChange={() => setBlank(false)} />Kopia av {editing?.name ?? "den nuvarande"}</label>
          <label className="flex items-center gap-2"><input type="radio" checked={blank} onChange={() => setBlank(true)} />Tom beskrivning (samma utseende)</label>
        </div>
        <div className="flex gap-2">
          <Button size="sm" disabled={!name.trim() || lib.busy} onClick={create}>Skapa{connected ? " och byt till" : ""}</Button>
          <Button size="sm" variant="ghost" onClick={() => setCreating(false)}>Avbryt</Button>
        </div>
      </div>}
    </div>
  </section>;
}
