// v114: Wi-Fi direct. Command Hub (https) talks straight to the robot's http API on the local network,
// allowed by Chrome's Local Network Access permission (fetch option targetAddressSpace). Only private
// IPv4 literals are accepted, so an NFC/URL parameter can never point the hub at a public host.
const PRIVATE = [/^10\./, /^192\.168\./, /^172\.(1[6-9]|2\d|3[01])\./];

export function privateIpv4(value: string | null | undefined): string | null {
  const v = (value ?? "").trim();
  const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(v);
  if (!m || m.slice(1).some((p) => Number(p) > 255 || (p.length > 1 && p.startsWith("0")))) return null;
  return PRIVATE.some((r) => r.test(v)) ? v : null;
}

/** The robot address from a hub link such as ...?via=nfc&robot=192.168.0.188, or null. */
export function robotFromSearch(search: string): string | null {
  return privateIpv4(new URLSearchParams(search).get("robot"));
}

export const directBase = (ip: string) => `http://${ip}`;

/** Address space for fetch() to a robot or bridge base URL (Chrome Local Network Access), or undefined. */
export function addressSpace(baseUrl: string): "local" | "loopback" | undefined {
  try {
    const u = new URL(baseUrl);
    if (u.protocol !== "http:") return undefined;
    if (u.hostname === "localhost" || u.hostname === "127.0.0.1") return "loopback";
    return privateIpv4(u.hostname) ? "local" : undefined;
  } catch { return undefined; }
}

/** The robot IP if the base URL is a direct robot address (not a bridge). */
export const directIp = (baseUrl: string): string | null => { try { return privateIpv4(new URL(baseUrl).hostname); } catch { return null; } };
