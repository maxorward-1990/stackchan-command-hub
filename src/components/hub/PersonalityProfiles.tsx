import { useEffect, useState } from "react";
import { toast } from "sonner";
import { Plus, RefreshCw, Send, Trash2 } from "lucide-react";
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { Label } from "@/components/ui/label";
import { Textarea } from "@/components/ui/textarea";
import { useLocal } from "@/lib/use-local";
import { robot } from "@/lib/gemini-robot";
import { DEFAULT_PROFILES, isPromptOnly, migrateLanguagePrompt, normalizeProfiles, type Profile, type ProfileLook } from "@/lib/personality-profiles";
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
  const current = profiles.find((p) => p.id === selected);

  useEffect(() => {
    if (!connection.connected || promptsRead) return;
    robot.prompts().then((p) => { setSys(migrateLanguagePrompt(p.system_prompt ?? "")); setPersona(p.persona_prompt ?? ""); setPromptsRead(true); }).catch(() => {});
  }, [connection.connected, promptsRead]);

  const choose = (p: Profile) => {
    setSelected(p.id); setSys(p.system); setPersona(p.persona);
    if (p.reactions) reactions.setTable(p.reactions);
    if (p.look) previewLook(p.look);
  };
  /** Prompts + reactions + look as shown now; reactions/look only when they were read from the robot. */
  const snapshot = (): Omit<Profile, "id" | "name"> => {
    const look = currentLook();
    return { system: sys, persona, ...(reactions.loaded ? { reactions: reactions.table } : {}), ...(look ? { look } : {}) };
  };
  const saveAsNew = () => {
    const p: Profile = { id: crypto.randomUUID(), name: newName.trim(), ...snapshot() };
    setStored([...profiles, p]); setSelected(p.id); setNewName("");
    toast.success(`Profilen ${p.name} sparad i webbläsaren`);
  };
  const update = () => {
    if (!current) return;
    setStored(profiles.map((p) => (p.id === current.id ? { id: p.id, name: p.name, ...snapshot() } : p)));
    toast.success(`Profilen ${current.name} uppdaterad`);
  };
  const send = () => connection.requestConnection(async () => {
    setBusy(true);
    try {
      await robot.savePrompts(sys, persona);
      if (reactions.loaded) await reactions.send(reactions.table);
      await sendLook();
      toast.success(current ? `${current.name} används nu – gäller från nästa samtal` : "Skickat till roboten – gäller från nästa samtal");
    } catch (e) { toast.error((e as Error).message); } finally { setBusy(false); }
  });
  const missing = !connection.connected ? "" : !currentLook() ? "Utseendet är inte hämtat ännu." : reactions.loaded === false ? "Reaktioner kräver firmware v92." : "";

  return <Card>
    <CardHeader><CardTitle>Profiler</CardTitle>
      <CardDescription>En profil är en hel karaktär: instruktioner, reaktioner i samtal och utseende (ögon, lampor, sovskärm, ansiktsdetaljer, undertext, ljudsignal, nick, handstyrning och tider för vila). Väckningsord, pekmeny, ljusstyrka och starttempo hör till roboten och ändras inte av en profil. Profilerna sparas i webbläsaren.</CardDescription></CardHeader>
    <CardContent className="space-y-4">
      <div className="flex flex-wrap gap-2" role="group" aria-label="Profiler">
        {profiles.map((p) => (
          <div key={p.id} className={`flex items-center rounded-md border ${p.id === selected ? "border-primary bg-secondary" : ""}`}>
            <Button size="sm" variant="ghost" aria-pressed={p.id === selected} onClick={() => choose(p)}>{p.name}</Button>
            <Button size="icon" variant="ghost" className="size-8" aria-label={`Ta bort ${p.name}`} onClick={() => { setStored(profiles.filter((x) => x.id !== p.id)); if (p.id === selected) setSelected(null); }}><Trash2 className="size-3.5" /></Button>
          </div>
        ))}
      </div>
      {current && isPromptOnly(current) && <p className="text-sm text-amber-700 dark:text-amber-400">{current.name} har bara instruktioner. Reaktionerna och utseendet nedan är robotens nuvarande – tryck "Uppdatera profilen" så sparas de i profilen.</p>}
      {current && !isPromptOnly(current) && <p className="text-sm text-muted-foreground">{current.name} visas nedan (reaktioner och utseende också). Inget är skickat än.</p>}
      <div className="grid gap-3 md:grid-cols-2">
        <div className="space-y-1"><Label htmlFor="profile-system">Instruktioner</Label><Textarea id="profile-system" rows={5} value={sys} onChange={(e) => setSys(e.target.value)} /></div>
        <div className="space-y-1"><Label htmlFor="profile-persona">Personlighet / stil</Label><Textarea id="profile-persona" rows={5} value={persona} onChange={(e) => setPersona(e.target.value)} /></div>
      </div>
      <div className="flex flex-wrap items-center gap-2">
        <Button disabled={busy} onClick={send}><Send />{current ? `Använd ${current.name} på roboten` : "Skicka till roboten"}</Button>
        {current && <Button variant="outline" disabled={busy} onClick={update}><RefreshCw />Uppdatera profilen</Button>}
        <Input className="w-48" value={newName} onChange={(e) => setNewName(e.target.value)} placeholder="Namn på ny profil" aria-label="Namn på ny profil" />
        <Button variant="outline" disabled={!newName.trim()} onClick={saveAsNew}><Plus />Spara som ny profil</Button>
      </div>
      <p className="text-xs text-muted-foreground">Skickar instruktionerna, reaktionstabellen och utseendet som de ser ut på sidan just nu. Gäller från nästa samtal. {missing}</p>
    </CardContent>
  </Card>;
}
