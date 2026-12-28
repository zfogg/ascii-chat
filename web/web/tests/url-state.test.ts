import { act, renderHook } from "@testing-library/react";
import {
  readUrlValue as readPackageUrlValue,
  useUrlState as usePackageUrlState,
  writeUrlValue as writePackageUrlValue,
} from "ascii-chat/util";
import { beforeEach, expect, test } from "vite-plus/test";
import { vi } from "vite-plus/test";
import { useUrlState } from "../src/hooks/useUrlState";
import {
  DEFAULT_CRYPTO_SETTINGS,
  readCryptoUrl,
  saveCryptoSettings,
  writeCryptoUrl,
} from "../src/utils/cryptoSettings";
import { migrateLegacyUrlState, readUrlValue, writeUrlValue } from "../src/utils/urlState";

beforeEach(() => {
  localStorage.clear();
  window.history.replaceState({ router: "preserved" }, "", "/client?unrelated=keep");
});

test("restores settings and dialog state after remount without losing adjacent updates", () => {
  const first = renderHook(() => ({
    settings: useUrlState("settings", false),
    devices: useUrlState("devices", false),
    render: useUrlState("render", {
      width: 640,
      flipX: true,
      paletteChars: "# & +",
    }),
  }));
  act(() => {
    first.result.current.settings[1](true);
    first.result.current.devices[1](true);
    first.result.current.render[1]({
      width: 800,
      flipX: false,
      paletteChars: "░ # & +",
    });
  });
  const params = new URLSearchParams(location.search);
  expect(params.has("render")).toBe(false);
  expect(params.get("width")).toBe("800");
  expect(params.get("flipX")).toBe("false");
  expect(params.get("paletteChars")).toBe("░ # & +");
  first.unmount();
  const restored = renderHook(() => useUrlState("render", { width: 640, flipX: true, paletteChars: "" }));
  expect(restored.result.current[0]).toEqual({
    width: 800,
    flipX: false,
    paletteChars: "░ # & +",
  });
  expect(readUrlValue("settings", false)).toBe(true);
  expect(readUrlValue("devices", false)).toBe(true);
  expect(new URLSearchParams(location.search).get("unrelated")).toBe("keep");
  expect(history.state).toEqual({ router: "preserved" });
  restored.unmount();
});

test("crypto controls round trip while passwords stay in the fragment", () => {
  const settings = {
    ...DEFAULT_CRYPTO_SETTINGS,
    customEncryption: false,
    password: "test #+& Unicode ░",
  };
  writeCryptoUrl(settings);
  expect(location.search).not.toContain("password");
  expect(new URLSearchParams(location.hash.slice(1)).get("password")).toBe(settings.password);
  expect(readCryptoUrl(DEFAULT_CRYPTO_SETTINGS)).toEqual(settings);
  writeCryptoUrl({ ...settings, password: "" });
  expect(readCryptoUrl(DEFAULT_CRYPTO_SETTINGS).password).toBe("");
});

test("nested URL fields retain the types of their defaults", () => {
  writeUrlValue("preview", { camera: { fps: 60, enabled: false } });
  expect(readUrlValue("preview", { camera: { fps: 30, enabled: true } })).toEqual({
    camera: { fps: 60, enabled: false },
  });
});

test("package URL state leaves unrelated host parameters alone", () => {
  history.replaceState(null, "", "/client?render=compact");
  const hook = renderHook(() => usePackageUrlState("panel", false));
  expect(new URLSearchParams(location.search).get("render")).toBe("compact");
  hook.unmount();
});

test("package URL objects are isolated by key", () => {
  writePackageUrlValue("preview", { width: 800 });
  writePackageUrlValue("export", { width: 1024 });
  expect(readPackageUrlValue("preview", { width: 0 }).width).toBe(800);
  expect(readPackageUrlValue("export", { width: 0 }).width).toBe(1024);
});

test("enabling URL persistence restores an existing value", () => {
  history.replaceState(null, "", "/client?panel=true");
  const hook = renderHook(
    ({ enabled }) => usePackageUrlState("panel", false, false, undefined, enabled),
    {
      initialProps: { enabled: false },
    },
  );
  expect(hook.result.current[0]).toBe(false);
  hook.rerender({ enabled: true });
  expect(hook.result.current[0]).toBe(true);
  expect(new URLSearchParams(location.search).get("panel")).toBe("true");
  hook.unmount();
});

test("crypto URL retains absent legacy encryption and can clear a stored identity", () => {
  const settings = {
    ...DEFAULT_CRYPTO_SETTINGS,
    customEncryption: true,
    activePrivateKeyId: "saved",
  };
  history.replaceState(
    null,
    "",
    `/client?cryptoOptions=${encodeURIComponent(JSON.stringify({ authenticationEnabled: false }))}`,
  );
  expect(readCryptoUrl(settings).customEncryption).toBe(true);
  history.replaceState(null, "", "/client?activePrivateKeyId=null");
  expect(readCryptoUrl(settings).activePrivateKeyId).toBeNull();
});

test("failed crypto storage leaves the URL unchanged", () => {
  const before = location.href;
  const spy = vi.spyOn(Storage.prototype, "setItem").mockImplementation(() => {
    throw new Error("storage full");
  });
  try {
    expect(() => saveCryptoSettings({ ...DEFAULT_CRYPTO_SETTINGS, customEncryption: false })).toThrow("storage full");
    expect(location.href).toBe(before);
  } finally {
    spy.mockRestore();
  }
});

test("malformed values fall back and explicit false survives", () => {
  writeUrlValue("render", { width: "wrong", flipX: false, extra: true });
  expect(readUrlValue("render", { width: 640, flipX: true })).toEqual({
    width: 640,
    flipX: false,
  });
  writeUrlValue("settings", "broken");
  expect(readUrlValue("settings", false)).toBe(false);
});

test("history navigation restores URL state", () => {
  const hook = renderHook(() => useUrlState("settings", false));
  act(() => {
    writeUrlValue("settings", true);
    window.dispatchEvent(new PopStateEvent("popstate"));
  });
  expect(hook.result.current[0]).toBe(true);
  hook.unmount();
});

test("upgrades JSON links without losing settings or overriding explicit fields", () => {
  const url = new URL(location.href);
  url.searchParams.set("render", JSON.stringify({ width: 800, flipX: false }));
  url.searchParams.set(
    "mediaDevices",
    JSON.stringify({
      cameraId: "camera & one",
      microphoneId: "mic",
      speakerId: "default",
    }),
  );
  url.searchParams.set(
    "cryptoOptions",
    JSON.stringify({
      customEncryption: true,
      activeVerificationKeyIds: { "client-server": "key-one" },
    }),
  );
  url.searchParams.set("width", "900");
  url.hash = "password=test%23password";
  history.replaceState(history.state, "", url);
  const defaults = { width: 640, flipX: true };
  expect(readUrlValue("render", defaults)).toEqual({
    width: 900,
    flipX: false,
  });
  migrateLegacyUrlState();
  const params = new URLSearchParams(location.search);
  for (const group of ["render", "cryptoOptions", "mediaDevices"]) {
    expect(params.has(group)).toBe(false);
  }
  expect(readUrlValue("render", defaults)).toEqual({
    width: 900,
    flipX: false,
  });
  expect(params.get("cameraId")).toBe("camera & one");
  expect(params.get("activeVerificationKeyIds.client-server")).toBe("key-one");
  expect(location.hash).toBe("#password=test%23password");
});

test("clearing or replacing selected keys does not restore saved selections", () => {
  const saved = {
    ...DEFAULT_CRYPTO_SETTINGS,
    activeVerificationKeyIds: { "client-server": "old" },
  };
  localStorage.setItem(
    "ascii-chat.crypto-settings.v1",
    JSON.stringify({
      ...saved,
      verificationKeys: [
        {
          id: "old",
          name: "Saved key",
          contents: "test public key",
          target: "client-server",
        },
      ],
    }),
  );
  writeCryptoUrl({
    ...saved,
    activeVerificationKeyIds: { "discovery-service": "new" },
  });
  expect(readCryptoUrl(saved).activeVerificationKeyIds).toEqual({
    "discovery-service": "new",
  });
  writeCryptoUrl({ ...saved, activeVerificationKeyIds: {} });
  expect(readCryptoUrl(saved).activeVerificationKeyIds).toEqual({});
  expect(new URLSearchParams(location.search).has("cryptoOptions")).toBe(false);
});

test("only changed settings are written and resetting them removes the params", () => {
  const hook = renderHook(() => ({
    render: useUrlState("render", { width: 640, height: 480, flipX: true }),
    settings: useUrlState("settings", false),
  }));
  expect(location.search).toBe("?unrelated=keep");
  act(() => {
    hook.result.current.render[1]({ width: 800, height: 480, flipX: true });
    hook.result.current.settings[1](true);
  });
  expect(new URLSearchParams(location.search).get("width")).toBe("800");
  expect(new URLSearchParams(location.search).has("height")).toBe(false);
  expect(new URLSearchParams(location.search).has("flipX")).toBe(false);
  act(() => {
    hook.result.current.render[1]({ width: 640, height: 480, flipX: true });
    hook.result.current.settings[1](false);
  });
  expect(location.search).toBe("?unrelated=keep");
  hook.unmount();
});

test("existing default params are removed on mount", () => {
  history.replaceState(
    null,
    "",
    "/client?width=640&height=480&flipX=true&settings=false&other=keep",
  );
  const hook = renderHook(() => ({
    render: useUrlState("render", { width: 640, height: 480, flipX: true }),
    settings: useUrlState("settings", false),
  }));
  expect(location.search).toBe("?other=keep");
  hook.unmount();
});

test("Zalgo levels round trip and reject invalid intensities", () => {
  const defaults = { zalgo: 0 };
  for (let zalgo = 1; zalgo <= 10; zalgo++) {
    writeUrlValue("render", { zalgo }, false, defaults);
    expect(readUrlValue("render", defaults)).toEqual({ zalgo });
  }
  for (const invalid of ["-1", "11", "1.5", "NaN", ""]) {
    window.history.replaceState({}, "", `/mirror?zalgo=${invalid}`);
    expect(readUrlValue("render", defaults)).toEqual(defaults);
  }
  writeUrlValue("render", defaults, false, defaults);
  expect(new URLSearchParams(location.search).has("zalgo")).toBe(false);
});

test.each([0, 1, 2, -1, 3, 1.5])("validates render mode %s from links", (mode) => {
  window.history.replaceState(null, "", `/mirror?renderMode=${mode}`);
  expect(readUrlValue("render", { renderMode: 0 }).renderMode).toBe(
    [0, 1, 2].includes(mode) ? mode : 0,
  );
});

test("writeUrlValue and useUrlState skip history.replaceState when the URL is unchanged", () => {
  window.history.replaceState(null, "", "/mirror?matrixRain=true");
  const replaceSpy = vi.spyOn(window.history, "replaceState");

  writeUrlValue("render", { matrixRain: true }, false, { matrixRain: false });
  expect(replaceSpy).not.toHaveBeenCalled();

  const hook = renderHook(
    ({ tick }) => {
      void tick;
      return useUrlState("fpsLimit", "auto", false, (value) => value);
    },
    { initialProps: { tick: 0 } },
  );
  expect(replaceSpy).not.toHaveBeenCalled();
  for (let tick = 1; tick <= 5; tick++) {
    hook.rerender({ tick });
  }
  expect(replaceSpy).not.toHaveBeenCalled();
  hook.unmount();
  replaceSpy.mockRestore();
});
