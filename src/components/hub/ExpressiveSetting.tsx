import { useEffect, useState } from "react";
import { toast } from "sonner";
import { Label } from "@/components/ui/label";
import { Select, SelectContent, SelectItem, SelectTrigger, SelectValue } from "@/components/ui/select";
import { robot, EXPRESSIVE_LEVELS, isExpressiveLevel, type ExpressiveLevel } from "@/lib/gemini-robot";
import { useRobotConnection } from "./RobotConnection";

/** v91: body language while talking, saved on the robot in Personality (default off). */
export function ExpressiveSetting() {
  const { connected } = useRobotConnection();
  const [level, setLevel] = useState<ExpressiveLevel | null>(null);
  useEffect(() => {
    if (!connected) { setLevel(null); return; }
    robot.personality().then((r) => setLevel(isExpressiveLevel(r.personality?.expressive) ? r.personality.expressive! : null)).catch(() => setLevel(null));
  }, [connected]);
  const save = async (v: string) => {
    if (!isExpressiveLevel(v)) return;
    try {
      const r = await robot.savePersonality({ expressive: v });
      if (!r.ok) throw new Error(r.error ?? "Roboten kunde inte spara");
      setLevel(v); toast.success("Sparat på roboten – gäller från nästa samtal");
    } catch (e) { toast.error((e as Error).message); }
  };
  return <div className="flex flex-wrap items-center justify-between gap-3 rounded-lg border p-3">
    <div><Label>Rörelser och känslor när den pratar</Label>
      <p className="text-xs text-muted-foreground">{level === null
        ? "Kräver firmware v91 och ansluten robot."
        : "Nickar, visar glad min eller tittar åt sidan medan den pratar i vanliga samtal. Kräver att huvudrörelser och känslor är påslagna under Förmågor."}</p></div>
    <Select value={level ?? undefined} disabled={level === null} onValueChange={(v) => void save(v)}>
      <SelectTrigger className="w-32"><SelectValue placeholder="—" /></SelectTrigger>
      <SelectContent>{EXPRESSIVE_LEVELS.map(([k, l]) => <SelectItem key={k} value={k}>{l}</SelectItem>)}</SelectContent>
    </Select>
  </div>;
}
