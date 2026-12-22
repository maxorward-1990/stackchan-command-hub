import { chunks } from "./robot-app-transfer";
import { FACE_KEYS, type FaceKey, type ProfileFaces } from "./face-images";
import { normalizeProfiles, withWakeDefaults, type Profile } from "./personality-profiles";

/**
 * Firmware v109: personality profiles stored on the robot (SD card, else internal flash) so the touch menu and voice
 * can switch them and every computer sees the same characters. Same limits as firmware/src/ProfilePolicy.h.
 * The profile text goes as UTF-8 JSON in base64 chunks ("put"), pictures per emotion ("face"), like /api/faces.
 */
export const ROBOT_PROFILE_MAX = 12;
export const ROBOT_PROFILE_JSON_MAX = 16384;
export type RobotProfileEntry = { id: string; name: string; faces?: Partial<Record<FaceKey, number>> };
export type RobotProfileList = { ok: boolean; storage: "sd" | "flash" | "none"; active: string | null; max: number; profiles: RobotProfileEntry[] };
export type RobotReply = { ok?: unknown; error?: unknown; json?: unknown; data?: unknown; total?: unknown };
export type ProfilesPost = (body: Record<string, unknown>) => Promise<RobotReply>;

const ID_RE = /^[A-Za-z0-9_-]{1,36}$/;
export const robotProfileId = (id: string) => (ID_RE.test(id) ? id : id.replace(/[^A-Za-z0-9_-]/g, "").slice(0, 36) || "profil");
const decodedLength = (b64: string) => (b64.length / 4) * 3 - (b64.endsWith("==") ? 2 : b64.endsWith("=") ? 1 : 0);
const toBase64 = (bytes: Uint8Array) => { let s = ""; for (const b of bytes) s += String.fromCharCode(b); return btoa(s); };
const fromBase64 = (b64: string) => Uint8Array.from(atob(b64), (c) => c.charCodeAt(0));

/**
 * The robot's copy of a profile: everything except the pictures, which travel separately. A look always carries the
 * wake phrase (task 28): the robot applies a look key by key, so a missing `wake_model` would keep the last profile's.
 */
export function profileJson(p: Profile): string {
  const { faces: _faces, look, ...rest } = p;
  return JSON.stringify({ ...rest, ...(look ? { look: withWakeDefaults(look) } : {}), id: robotProfileId(p.id), name: p.name.trim().slice(0, 40) });
}
/** Returns an error (Swedish) when the robot would refuse the profile. */
export function profileProblem(p: Profile): string | null {
  const bytes = new TextEncoder().encode(profileJson(p)).length;
  if (!p.name.trim()) return "Profilen saknar namn.";
  if (new TextEncoder().encode(p.name.trim()).length > 40) return `Namnet ${p.name} är för långt för roboten (högst 40 tecken).`;
  if (new TextEncoder().encode(p.system).length > 4096 || new TextEncoder().encode(p.persona).length > 4096) return `${p.name}: instruktionerna är för långa för roboten (högst 4096 tecken var).`;
  if (bytes > ROBOT_PROFILE_JSON_MAX) return `${p.name} är för stor för roboten (${bytes} av ${ROBOT_PROFILE_JSON_MAX} byte).`;
  return null;
}
/** Base64 pieces that each decode on their own (3072 bytes = 4096 characters). */
export function jsonChunks(json: string): { data: string; offset: number; total: number }[] {
  const bytes = new TextEncoder().encode(json);
  const out = [];
  for (let o = 0; o < bytes.length; o += 3072) out.push({ data: toBase64(bytes.subarray(o, o + 3072)), offset: o, total: bytes.length });
  return out;
}

/**
 * Stores a profile on the robot. Pictures the robot already has with the same size are not sent again; pictures the
 * profile no longer has are removed.
 */
export async function uploadProfile(p: Profile, post: ProfilesPost, onRobot?: RobotProfileEntry, onProgress?: (done: number, total: number) => void) {
  const problem = profileProblem(p);
  if (problem) throw new Error(problem);
  const id = robotProfileId(p.id);
  const faces: ProfileFaces = p.faces ?? {};
  const have = onRobot?.faces ?? {};
  const uploads = FACE_KEYS.filter((k) => faces[k] && have[k] !== decodedLength(faces[k] as string));
  const removals = FACE_KEYS.filter((k) => !faces[k] && have[k] !== undefined);
  const parts = jsonChunks(profileJson(p));
  const total = parts.length + uploads.reduce((n, k) => n + chunks(faces[k] as string).length, 0) + removals.length;
  let done = 0;
  const check = (r: RobotReply) => { if (r.ok === false) throw new Error(robotRefusal(r.error, p.name)); };
  for (const c of parts) { check(await post({ action: "put", id, ...c })); onProgress?.(++done, total); }
  for (const k of uploads) {
    const b64 = faces[k] as string, size = decodedLength(b64);
    let offset = 0;
    for (const data of chunks(b64)) {
      check(await post({ action: "face", id, emotion: k, offset, total: size, data }));
      offset += decodedLength(data);
      onProgress?.(++done, total);
    }
  }
  for (const k of removals) { check(await post({ action: "face_delete", id, emotion: k })); onProgress?.(++done, total); }
  return { pictures: uploads.length, removed: removals.length };
}

/** Reads one profile's text (no pictures) from the robot into the browser's format; null if it is unusable. */
export async function readRobotProfile(entry: RobotProfileEntry, post: ProfilesPost): Promise<Profile | null> {
  const got = await post({ action: "get", id: entry.id });
  if (got.ok === false || typeof got.json !== "string") return null;
  let raw: unknown;
  try { raw = JSON.parse(got.json); } catch { return null; }
  if (!raw || typeof raw !== "object") return null;
  const [p] = normalizeProfiles([{ ...(raw as object), id: entry.id, faces: undefined }]);
  return p ?? null;
}
/** Reads one profile's pictures from the robot (only those its list entry names). */
async function readRobotFaces(entry: RobotProfileEntry, post: ProfilesPost): Promise<ProfileFaces> {
  const faces: ProfileFaces = {};
  for (const k of FACE_KEYS) {
    if (entry.faces?.[k] === undefined) continue;
    let b64 = "", offset = 0, total = 1;
    while (offset < total) {
      const r = await post({ action: "face_get", id: entry.id, emotion: k, offset });
      if (r.ok === false || typeof r.data !== "string" || typeof r.total !== "number" || !r.data) break;
      b64 += r.data; total = r.total; offset += decodedLength(r.data);
    }
    if (b64 && offset === total) faces[k] = toBase64(fromBase64(b64));  // one clean base64 string
  }
  return faces;
}
/** Reads one profile (with its pictures) from the robot into the browser's format; null if it is unusable. */
export async function downloadProfile(entry: RobotProfileEntry, post: ProfilesPost): Promise<Profile | null> {
  const p = await readRobotProfile(entry, post);
  if (!p) return null;
  const faces = await readRobotFaces(entry, post);
  return Object.keys(faces).length ? { ...p, faces } : p;
}

/*
 * Two-way sync (owner 2026-12-05): before, only profiles missing in the browser were fetched, so a browser's old copy
 * was shown in the editors and "Använd"/"Uppdatera" silently wrote it back over a newer robot copy. Now the newer
 * copy (by `updated`) wins on either side; when neither side can tell (no or equal stamps) the owner chooses.
 */
/** Same text, reactions and look (pictures and stamp not compared). */
const unstamped = ({ updated: _u, ...p }: Profile): Profile => p;
export const sameProfileText = (a: Profile, b: Profile) => profileJson(unstamped(a)) === profileJson(unstamped(b));
/** True when the browser's pictures are the ones the robot lists (same emotions, same sizes). */
export const facesMatch = (faces: ProfileFaces | undefined, onRobot: RobotProfileEntry["faces"]) =>
  FACE_KEYS.every((k) => (faces?.[k] ? decodedLength(faces[k] as string) : undefined) === onRobot?.[k]);
export type SyncDecision = "same" | "pull" | "push" | "conflict";
export function syncDecision(local: Profile, onRobot: Profile, robotFaces?: RobotProfileEntry["faces"]): SyncDecision {
  // A robot copy stored before the wake keys (task 28) looks the same here, but the robot keeps the previous
  // profile's phrase when it applies it (stress test 2026-12-10: Michael after "Hej du" stayed on "Hej du").
  if (sameProfileText(local, onRobot) && facesMatch(local.faces, robotFaces)) return lacksWakeKeys(onRobot) ? "push" : "same";
  const l = local.updated ?? 0, r = onRobot.updated ?? 0;
  return l > r ? "push" : r > l ? "pull" : "conflict";
}
/** A stored look without the wake phrase: the robot would keep whatever phrase the previous profile set. */
export const lacksWakeKeys = (p: Profile) => !!p.look && (p.look.wake_model === undefined || p.look.wake_cutoff_milli === undefined);
/** Swedish names of the parts that differ, for the conflict question. */
export function differingParts(a: Profile, b: Profile, robotFaces?: RobotProfileEntry["faces"]): string[] {
  const j = (x: unknown) => JSON.stringify(x ?? null);
  const out: string[] = [];
  if (a.name.trim() !== b.name.trim()) out.push("namn");
  if (a.system !== b.system) out.push("instruktioner");
  if (a.persona !== b.persona) out.push("personlighet");
  if (j(a.reactions) !== j(b.reactions)) out.push("reaktioner");
  const wake = (p: Profile) => j(p.look ? withWakeDefaults(p.look).wake_model : "");
  const { wake_model: _a, wake_cutoff_milli: _b, content_mode: _e, ...lookA } = a.look ?? {};
  const { wake_model: _c, wake_cutoff_milli: _d, content_mode: _f, ...lookB } = b.look ?? {};
  if (j(a.look ? lookA : null) !== j(b.look ? lookB : null)) out.push("utseende");
  if (wake(a) !== wake(b)) out.push("väckningsord");
  const mode = (p: Profile) => (p.look ? withWakeDefaults(p.look).content_mode : "standard");
  if (mode(a) !== mode(b)) out.push("innehållsläge");
  if (!facesMatch(a.faces, robotFaces)) out.push("ansiktsbilder");
  return out;
}
/** The robot's copy in the browser: its text, the browser's id, and its pictures (fetched only when they differ). */
export async function pullProfile(local: Profile, onRobot: Profile, entry: RobotProfileEntry, post: ProfilesPost): Promise<Profile> {
  const faces = facesMatch(local.faces, entry.faces) ? local.faces : await readRobotFaces(entry, post);
  const { faces: _f, ...text } = onRobot;
  return { ...text, id: local.id, ...(faces && Object.keys(faces).length ? { faces } : {}) };
}

/** Browser profiles the robot does not hold yet (by id), in the browser's order. */
export const notOnRobot = (local: Profile[], list: RobotProfileList | null) =>
  !list ? [] : local.filter((p) => !list.profiles.some((r) => r.id === robotProfileId(p.id)));
/** Robot profiles this browser lacks (by id). */
/** The robot's refusal in plain Swedish (stress test 2026-12-10: "too_many_profiles" reached the owner as is). */
export function robotRefusal(error: unknown, name: string): string {
  if (error === "too_many_profiles") return `${name} får inte plats: roboten rymmer högst ${ROBOT_PROFILE_MAX} personligheter. Ta bort någon först.`;
  if (error === "storage_full" || error === "storage_write_failed") return `${name} kunde inte sparas: robotens minne är fullt.`;
  return `Roboten svarade ${String(error ?? "fel")} för ${name}`;
}
/** True when the robot cannot take `p` as a new personality (it is not there yet and all places are used). */
export const robotFull = (p: Profile, list: RobotProfileList | null) =>
  !!list && list.profiles.length >= (list.max || ROBOT_PROFILE_MAX) && !list.profiles.some((r) => r.id === robotProfileId(p.id));
/**
 * Personalities removed in the browser while the robot was away (stress test 2026-12-10: the next sync fetched them
 * back). `remove` = robot copies to delete now; the robot's active one is kept (it was chosen there since) and
 * `keep` = ids still waiting for a robot that has them.
 */
export function pendingDeletes(deleted: string[], list: RobotProfileList) {
  const remove = list.profiles.filter((r) => deleted.includes(r.id) && r.id !== list.active);
  const keep = deleted.filter((id) => !list.profiles.some((r) => r.id === id));
  return { remove, keep };
}
export const notInBrowser = (local: Profile[], list: RobotProfileList | null) =>
  !list ? [] : list.profiles.filter((r) => !local.some((p) => robotProfileId(p.id) === r.id));
