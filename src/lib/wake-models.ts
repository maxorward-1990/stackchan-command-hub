/**
 * Task 28 (firmware v112): owner-trained microWakeWord models (ESPHome format: <name>.tflite + <name>.json manifest)
 * stored in the robot's LittleFS /wake and chosen per profile with personality `wake_model`. Same limits as
 * firmware/src/MicroWakePolicy.h; uploaded through the shared robot client in base64 chunks like profiles and faces.
 */
export const WAKE_NAME_MAX = 31;
export const WAKE_MODEL_MAX_BYTES = 200 * 1024;
export const WAKE_MANIFEST_MAX_BYTES = 2048;
const CHUNK_BYTES = 3072; // 4096 base64 characters, the robot's chunk limit

export type WakeModelEntry = { name: string; model_bytes: number; valid: boolean; word?: string; cutoff?: number; window?: number; error?: string };
export type WakeModelList = { ok: boolean; active: string; max_model_bytes: number; models: WakeModelEntry[] };
export type WakePost = (body: Record<string, unknown>) => Promise<{ ok?: unknown; error?: unknown }>;
export type WakeFiles = { name: string; model: Uint8Array; manifest: Uint8Array; word: string; cutoff: number };

/** "Hej_Din-Horunge.tflite" -> "hej_din_horunge": the robot accepts only a-z, 0-9 and '_' (at most 31). */
export function wakeModelName(fileName: string): string | null {
  const base = fileName.replace(/^.*[\\/]/, "").replace(/\.(tflite|json)$/i, "").toLowerCase()
    .normalize("NFD").replace(/[̀-ͯ]/g, "")
    .replace(/[^a-z0-9_]+/g, "_").replace(/_+/g, "_").replace(/^_|_$/g, "").slice(0, WAKE_NAME_MAX).replace(/_$/, "");
  return base ? base : null;
}

/** The fields the robot checks in an ESPHome microWakeWord manifest (checkManifest in MicroWakePolicy.h). */
export function manifestProblem(text: string): { problem: string } | { word: string; cutoff: number } {
  let m: unknown;
  try { m = JSON.parse(text); } catch { return { problem: "JSON-filen går inte att läsa." }; }
  const o = (m && typeof m === "object" ? m : {}) as { wake_word?: unknown; micro?: Record<string, unknown> };
  const micro = o.micro ?? {};
  const cutoff = Number(micro["probability_cutoff"]), window = Number(micro["sliding_window_size"]);
  const arena = Number(micro["tensor_arena_size"]), step = Number(micro["feature_step_size"]);
  if (!(cutoff >= 0.5 && cutoff <= 0.995)) return { problem: "Manifestets probability_cutoff måste vara 0,5–0,995." };
  if (!(window >= 1 && window <= 10)) return { problem: "Manifestets sliding_window_size är ogiltigt." };
  if (!(arena >= 4096 && arena <= 128 * 1024)) return { problem: "Manifestets tensor_arena_size är ogiltigt (4–128 KB)." };
  if (step !== 10 && step !== 20) return { problem: "Manifestets feature_step_size måste vara 10 eller 20." };
  return { word: typeof o.wake_word === "string" ? o.wake_word.slice(0, 40) : "", cutoff };
}

/** Pairs the chosen files: exactly one .tflite and one .json; the model's file name gives the robot's name. */
export function pairWakeFiles(files: { name: string; bytes: Uint8Array }[]): WakeFiles | { problem: string } {
  const models = files.filter((f) => /\.tflite$/i.test(f.name)), manifests = files.filter((f) => /\.json$/i.test(f.name));
  if (models.length !== 1 || manifests.length !== 1) return { problem: "Välj modellfilen (.tflite) och dess manifest (.json) samtidigt." };
  const model = models[0]!, manifest = manifests[0]!;
  const name = wakeModelName(model.name);
  if (!name) return { problem: "Modellfilens namn behöver minst en bokstav eller siffra." };
  const b = model.bytes;
  if (b.length < 16 || b[4] !== 0x54 || b[5] !== 0x46 || b[6] !== 0x4c || b[7] !== 0x33) return { problem: `${model.name} är ingen TFLite-modell.` };
  if (b.length > WAKE_MODEL_MAX_BYTES) return { problem: `${model.name} är för stor (${Math.round(b.length / 1024)} KB av 200 KB).` };
  if (manifest.bytes.length > WAKE_MANIFEST_MAX_BYTES) return { problem: `${manifest.name} är för stor (högst 2 KB).` };
  const m = manifestProblem(new TextDecoder().decode(manifest.bytes));
  if ("problem" in m) return m;
  return { name, model: b, manifest: manifest.bytes, word: m.word, cutoff: m.cutoff };
}

const toBase64 = (bytes: Uint8Array) => { let s = ""; for (const b of bytes) s += String.fromCharCode(b); return btoa(s); };

/** Model first, then the manifest; the robot validates each complete file before it replaces the live one. */
export async function uploadWakeModel(w: WakeFiles, post: WakePost, onProgress?: (done: number, total: number) => void) {
  const parts: { file: "model" | "manifest"; bytes: Uint8Array }[] = [{ file: "model", bytes: w.model }, { file: "manifest", bytes: w.manifest }];
  const total = parts.reduce((n, p) => n + Math.ceil(p.bytes.length / CHUNK_BYTES), 0);
  let done = 0;
  for (const { file, bytes } of parts) {
    for (let offset = 0; offset < bytes.length; offset += CHUNK_BYTES) {
      const r = await post({ action: "put", name: w.name, file, total: bytes.length, offset, data: toBase64(bytes.subarray(offset, offset + CHUNK_BYTES)) });
      if (r.ok === false) throw new Error(`Roboten svarade ${String(r.error ?? "fel")} för ${w.name} (${file === "model" ? "modellen" : "manifestet"})`);
      onProgress?.(++done, total);
    }
  }
}

/** Label for a model in lists: the manifest's phrase when there is one. */
export const wakeModelLabel = (m: WakeModelEntry) => (m.word ? `${m.word} (${m.name})` : m.name) + (m.valid ? "" : " – trasig");
