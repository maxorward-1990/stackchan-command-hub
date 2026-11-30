import { chunks } from "./robot-app-transfer";

/**
 * Task 17 part 2 (firmware v103): a profile can give each emotion its own picture, shown on the robot instead of
 * the drawn face. Same names, order and limits as firmware/src/FaceImagePolicy.h; sent as base64 chunks to /api/faces.
 */
export const FACE_KEYS = ["neutral", "listening", "thinking", "looking", "speaking", "happy", "found", "angry", "error", "sleep"] as const;
export type FaceKey = (typeof FACE_KEYS)[number];
export type ProfileFaces = Partial<Record<FaceKey, string>>;
export const FACE_LABELS: Record<FaceKey, string> = {
  neutral: "Neutral", listening: "Lyssnar", thinking: "Tänker", looking: "Tittar (kamera)", speaking: "Pratar",
  happy: "Glad", found: "Hittade", angry: "Arg", error: "Fel / förvirrad", sleep: "Sover (sovskärm)",
};
export const FACE_MAX_BYTES = 40960;
/** Largest base64 text whose decoded JPEG still fits FACE_MAX_BYTES. */
export const FACE_MAX_BASE64 = Math.floor(FACE_MAX_BYTES / 3) * 4;
const decodedLength = (b64: string) => (b64.length / 4) * 3 - (b64.endsWith("==") ? 2 : b64.endsWith("=") ? 1 : 0);
const isJpegBase64 = (v: unknown): v is string =>
  typeof v === "string" && v.startsWith("/9j/") && v.length % 4 === 0 && v.length <= FACE_MAX_BASE64 && /^[A-Za-z0-9+/]+=*$/.test(v);

/** Keeps only known emotions with a plausible bounded JPEG; undefined when nothing is left. */
export function normalizeFaces(raw: unknown): ProfileFaces | undefined {
  if (!raw || typeof raw !== "object") return undefined;
  const out: ProfileFaces = {};
  for (const k of FACE_KEYS) { const v = (raw as Record<string, unknown>)[k]; if (isJpegBase64(v)) out[k] = v; }
  return Object.keys(out).length ? out : undefined;
}

export type FacesPost = (body: Record<string, unknown>) => Promise<unknown>;

/**
 * Makes the robot show exactly the profile's pictures: uploads each one chunk by chunk, then removes pictures the
 * robot has (`robotFaces`, from GET /api/faces) that the profile does not.
 */
export async function sendFaces(faces: ProfileFaces, robotFaces: readonly string[], post: FacesPost, onProgress?: (done: number, total: number) => void) {
  const uploads = FACE_KEYS.filter((k) => faces[k]).map((k) => ({ emotion: k, base64: faces[k] as string }));
  const removals = robotFaces.filter((k) => (FACE_KEYS as readonly string[]).includes(k) && !faces[k as FaceKey]);
  const total = uploads.reduce((n, u) => n + chunks(u.base64).length, 0) + removals.length;
  let done = 0;
  for (const u of uploads) {
    const size = decodedLength(u.base64);
    let offset = 0;
    for (const data of chunks(u.base64)) {
      await post({ action: "upload", emotion: u.emotion, offset, total: size, data });
      offset += decodedLength(data);
      onProgress?.(++done, total);
    }
  }
  for (const emotion of removals) { await post({ action: "delete", emotion }); onProgress?.(++done, total); }
  return { uploaded: uploads.length, removed: removals.length };
}
