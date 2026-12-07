import { describe, expect, it } from "vitest";
import { addressSpace, directBase, directIp, privateIpv4, robotFromSearch } from "./robot-address";

describe("Wi-Fi direct robot address", () => {
  it("accepts only private IPv4 literals", () => {
    expect(privateIpv4("192.168.0.188")).toBe("192.168.0.188");
    expect(privateIpv4("10.161.241.68")).toBe("10.161.241.68");
    expect(privateIpv4("172.20.1.2")).toBe("172.20.1.2");
    for (const bad of ["8.8.8.8", "172.32.0.1", "192.168.0.256", "192.168.0.01", "evil.com", "", "192.168.0.1:80", " 10.0.0.1/x"]) expect(privateIpv4(bad)).toBeNull();
  });
  it("reads the NFC link parameter", () => {
    expect(robotFromSearch("?via=nfc&robot=10.161.241.68")).toBe("10.161.241.68");
    expect(robotFromSearch("?robot=1.2.3.4")).toBeNull();
    expect(robotFromSearch("?via=nfc")).toBeNull();
  });
  it("marks local and loopback targets for Local Network Access", () => {
    expect(addressSpace(directBase("192.168.0.188"))).toBe("local");
    expect(addressSpace("http://localhost:8787")).toBe("loopback");
    expect(addressSpace("https://example.com")).toBeUndefined();
    expect(directIp("http://192.168.0.188")).toBe("192.168.0.188");
    expect(directIp("http://localhost:8787")).toBeNull();
  });
});
