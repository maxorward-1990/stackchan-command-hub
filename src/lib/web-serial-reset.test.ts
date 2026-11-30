import { describe, expect, it } from "vitest";
import { releaseResetLines } from "./web-serial";

describe("USB reset lines", () => {
  it("lowers RTS before DTR so the ESP32-S3 never sees RTS=1/DTR=0 (that reboots the robot)", async () => {
    const calls: Record<string, boolean>[] = [];
    const port = { open: async () => {}, close: async () => {}, readable: null, writable: null,
      setSignals: async (s: Record<string, boolean>) => { calls.push(s); } };
    await releaseResetLines(port);
    expect(calls).toEqual([{ requestToSend: false }, { dataTerminalReady: false }]);
  });
  it("does nothing when the browser lacks setSignals", async () => {
    await expect(releaseResetLines({ open: async () => {}, close: async () => {}, readable: null, writable: null })).resolves.toBeUndefined();
  });
});
