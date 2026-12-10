import { act, fireEvent, render, renderHook, screen } from "@testing-library/react";
import {
  AsciiChatCryptoModal,
  AsciiChatProvider,
  AsciiChatSettingsModal,
  useAsciiChatContext,
} from "ascii-chat/react";
import { expect, test } from "vite-plus/test";
import { useRenderSettings } from "../../src/hooks/useRenderSettings";
import { useUrlOption } from "../../src/hooks/useUrlOption";

function ContextConsumer() {
  const { options, cryptoSettings, setCryptoSettings, devicePreferences, setDevicePreferences } =
    useAsciiChatContext();
  return (
    <>
      <output data-testid="options">{JSON.stringify(options)}</output>
      <output data-testid="crypto">{cryptoSettings.password}</output>
      <output data-testid="authentication">{String(cryptoSettings.authenticationEnabled)}</output>
      <output data-testid="device">{devicePreferences.cameraId}</output>
      <button
        onClick={() => setCryptoSettings((current) => ({ ...current, password: "test-password" }))}
      >
        Set key
      </button>
      <button
        onClick={() => setDevicePreferences((current) => ({ ...current, cameraId: "camera-1" }))}
      >
        Set device
      </button>
    </>
  );
}

test("shares native options, crypto settings, and device preferences between consumers", () => {
  render(
    <AsciiChatProvider initialOptions={{ face_follow: false }}>
      <ContextConsumer />
      <AsciiChatSettingsModal open onClose={() => {}} mode={2} />
    </AsciiChatProvider>,
  );
  fireEvent.click(screen.getByRole("switch", { name: "Face follow" }));
  expect(JSON.parse(screen.getByTestId("options").textContent!)).toMatchObject({
    face_follow: true,
  });
  fireEvent.click(screen.getByText("Set key"));
  expect(screen.getByTestId("crypto").textContent).toBe("test-password");
  fireEvent.click(screen.getByText("Set device"));
  expect(screen.getByTestId("device").textContent).toBe("camera-1");
});

test("crypto dialog saves changes to the shared context", () => {
  render(
    <AsciiChatProvider>
      <ContextConsumer />
      <AsciiChatCryptoModal open onClose={() => {}} />
    </AsciiChatProvider>,
  );
  fireEvent.click(screen.getByRole("switch", { name: "Require authentication" }));
  fireEvent.click(screen.getByRole("button", { name: "Save security settings" }));
  expect(screen.getByTestId("authentication").textContent).toBe("false");
});

test("keeps web renderer settings and context options in sync in both directions", () => {
  window.history.replaceState(null, "", "/mirror");
  const hook = renderHook(
    () => ({ context: useAsciiChatContext(), settings: useRenderSettings() }),
    {
      wrapper: ({ children }) => <AsciiChatProvider>{children}</AsciiChatProvider>,
    },
  );
  act(() => hook.result.current.settings[1]((current) => ({ ...current, faceFollow: true })));
  expect(hook.result.current.context.options.face_follow).toBe(true);
  act(() =>
    hook.result.current.context.setOptions((current) => ({ ...current, face_follow: false })),
  );
  expect(hook.result.current.settings[0].faceFollow).toBe(false);
});

test("keeps connection inputs, URL navigation, and native options in sync", () => {
  window.history.replaceState(null, "", "/client?turnUsername=first");
  const hook = renderHook(
    () => ({
      context: useAsciiChatContext(),
      input: useUrlOption("turnUsername", "turn_username", ""),
      settings: useRenderSettings(),
    }),
    {
      wrapper: ({ children }) => <AsciiChatProvider>{children}</AsciiChatProvider>,
    },
  );
  expect(hook.result.current.context.options.turn_username).toBe("first");
  act(() => hook.result.current.input[1]("second"));
  expect(hook.result.current.context.options.turn_username).toBe("second");
  expect(new URLSearchParams(location.search).get("turnUsername")).toBe("second");
  act(() =>
    hook.result.current.context.setOptions((current) => ({ ...current, turn_username: "third" })),
  );
  expect(hook.result.current.input[0]).toBe("third");
  expect(new URLSearchParams(location.search).get("turnUsername")).toBe("third");
  act(() => {
    window.history.replaceState(null, "", "/client?turnUsername=fourth");
    window.dispatchEvent(new PopStateEvent("popstate"));
  });
  expect(hook.result.current.context.options.turn_username).toBe("fourth");
});
