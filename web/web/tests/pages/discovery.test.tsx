import "@testing-library/jest-dom/vitest";
import { HeadingProvider } from "@ascii-chat/shared/components";
import { fetchSessionStrings } from "@ascii-chat/shared/utils";
import {
  act,
  cleanup,
  fireEvent,
  render,
  screen,
  waitFor,
} from "@testing-library/react";
import userEvent from "@testing-library/user-event";
import { StrictMode, useEffect } from "react";
import {
  afterEach,
  beforeEach,
  describe,
  expect,
  it,
  vi,
} from "vite-plus/test";
import { LOCKED_SETTINGS_HELP } from "../../src/components/lockedSettings";
import type { DiscoveryOptions } from "../../src/network/WebRTCSession";
import { ClientPage } from "../../src/pages/Client";
import { ConnectionState } from "../../src/wasm/client";
vi.mock("@ascii-chat/shared/utils", async (importOriginal) => ({
  ...(await importOriginal<object>()),
  fetchSessionStrings: vi.fn().mockResolvedValue(["quiet-river-otter"]),
}));

// Keep the page and its controls real; replace network, media, and WASM boundaries.
const backend = vi.hoisted(() => ({
  state: 0,
  status: "Disconnected",
  error: "",
  options: undefined as
    | { autoConnect?: boolean; discovery?: DiscoveryOptions }
    | undefined,
  connect: vi.fn<() => Promise<void>>(),
  disconnect: vi.fn(),
  stopWebcam: vi.fn(),
  startWebcam: vi.fn(),
  clientRef: { current: null },
  setError: vi.fn(),
}));
vi.mock("../../src/hooks", () => ({
  useClientConnection: (options: {
    autoConnect?: boolean;
    discovery?: DiscoveryOptions;
  }) => {
    backend.options = options;
    return {
      clientRef: backend.clientRef,
      connectionState: backend.state,
      status: backend.status,
      error: backend.error,
      publicKey: "",
      showModal: false,
      setShowModal: vi.fn(),
      setError: backend.setError,
      wasmInitialized: false,
      connectToServer: backend.connect,
      handleDisconnect: backend.disconnect,
    };
  },
  applyMirrorWasmSettings: vi.fn(),
  setMirrorWasmDimensions: vi.fn(),
  useCanvasCapture: () => ({ captureFrame: vi.fn() }),
  useRenderLoop: () => ({ startRenderLoop: vi.fn() }),
  useWebcamStream: () => ({
    startWebcam: backend.startWebcam,
    stopWebcam: backend.stopWebcam,
    isWebcamRunning: false,
  }),
}));
vi.mock("@ascii-chat/shared/wasm", async (importOriginal) => ({
  ...(await importOriginal<object>()),
  initMirrorWasm: vi.fn().mockResolvedValue(undefined),
  adoptMirrorWasmModule: vi.fn(),
}));
vi.mock("../../src/wasm/client", async (importOriginal) => ({
  ...(await importOriginal<object>()),
  initClientWasm: vi.fn().mockResolvedValue(undefined),
  getClientWasmModule: () => ({}),
  cleanupClientWasm: vi.fn(),
}));
vi.mock("../../src/wasm/dist/mirror.js", () => ({ default: vi.fn() }));
vi.mock("../../src/components", async () => ({
  ...(await import("../../src/components/shared/BinarySettings")),
  ...(await import("../../src/components/PageLayout")),
  ...(await import("../../src/components/PageControlBar")),
  ...(await import("../../src/components/ModeHeader")),
  AsciiChatWebHead: () => null,
  ConnectionPanelModal: () => null,
  AsciiCanvas: ({
    onDimensionsChange,
  }: {
    onDimensionsChange: (dimensions: { cols: number; rows: number }) => void;
  }) => {
    useEffect(
      () => onDimensionsChange({ cols: 80, rows: 40 }),
      [onDimensionsChange],
    );
    return null;
  },
}));

const fieldNames = [
  "Discovery service URL",
  "Session name",
  "Session password",
  "Connection route",
  "STUN URLs",
  "TURN URLs",
  "TURN username",
  "TURN password",
];
async function openPage() {
  const view = render(<ClientPage discoveryMode />, {
    wrapper: HeadingProvider,
  });
  await act(async () => {});
  return view;
}
function expandConnectionSettings() {
  fireEvent.click(screen.getByText("Connection settings", { exact: true }));
}
function expectFieldsDisabled(disabled: boolean) {
  for (const name of fieldNames) {
    const input = screen.getByLabelText(name, { exact: true });
    if (disabled) expect(input).toBeDisabled();
    else expect(input).toBeEnabled();
  }
}
beforeEach(() => {
  vi.clearAllMocks();
  backend.state = ConnectionState.DISCONNECTED;
  backend.status = "Disconnected";
  backend.error = "";
  backend.connect.mockResolvedValue(undefined);
  window.history.replaceState({}, "", "/discovery");
});
afterEach(() => {
  cleanup();
  vi.useRealTimers();
});

describe("Discovery page", () => {
  it("creates in this browser and displays the discovery-confirmed name", async () => {
    await openPage();
    fireEvent.change(
      screen.getByLabelText("Session password", { exact: true }),
      {
        target: { value: "test-password" },
      },
    );
    await userEvent.click(
      screen.getByRole("button", { name: "Create session" }),
    );
    expect(backend.options?.discovery?.createSession).toBe(true);
    expect(screen.queryByLabelText("Session host URL")).not.toBeInTheDocument();
    act(() => backend.options?.discovery?.onCreated?.("calm-lake-fox"));
    expect(screen.getByRole("button", { name: "Copy name" })).toBeVisible();
    expect(
      (screen.getByLabelText("Join link") as HTMLInputElement).value,
    ).toContain("#sessionPassword=test-password");
  });

  it("keeps the browser client disconnected until Connect is clicked", async () => {
    window.history.replaceState(
      {},
      "",
      "/client?serverUrl=ws%3A%2F%2Flocalhost%3A29999",
    );
    const view = render(<ClientPage />, { wrapper: HeadingProvider });
    await act(async () => {});

    expect(backend.options?.autoConnect).toBe(false);
    expect(backend.connect).not.toHaveBeenCalled();
    expect(screen.getByRole("button", { name: "Connect" })).toBeEnabled();
    view.unmount();
  });

  it("allows a link to request one browser-client connection", async () => {
    window.history.replaceState({}, "", "/client?connect");
    const view = render(<ClientPage />, { wrapper: HeadingProvider });
    await act(async () => {});

    await waitFor(() => expect(backend.connect).toHaveBeenCalledOnce());
    view.unmount();
  });

  it.each([ConnectionState.CONNECTING, ConnectionState.HANDSHAKE])(
    "lets the browser client cancel while connection state is %s",
    async (state) => {
      backend.state = state;
      window.history.replaceState({}, "", "/client");
      await act(async () => {
        render(<ClientPage />, { wrapper: HeadingProvider });
      });

      await userEvent.click(screen.getByRole("button", { name: "Cancel" }));
      expect(backend.disconnect).toHaveBeenCalledOnce();
      expect(backend.stopWebcam).toHaveBeenCalledOnce();
    },
  );

  it.each([
    ["client", false],
    ["discovery", true],
  ])(
    "opens working shared settings on the %s route",
    async (_, discoveryMode) => {
      const view = render(<ClientPage discoveryMode={discoveryMode} />, {
        wrapper: HeadingProvider,
      });
      await act(async () => {});

      const button = screen.getByRole("button", { name: "Settings" });
      expect(button).toHaveAttribute("aria-expanded", "false");
      await userEvent.click(button);
      expect(button).toHaveAttribute("aria-expanded", "true");

      const slider = screen.getByRole("slider");
      fireEvent.change(slider, { target: { value: "30" } });
      expect(slider).toHaveValue("30");
      await userEvent.click(screen.getByRole("button", { name: "Animation" }));
      expect(
        screen.getByRole("button", { name: "🟢 Animation" }),
      ).toBeInTheDocument();
      expect(screen.getByText("Matrix Digital Rain")).toBeInTheDocument();

      view.unmount();
    },
  );

  it("loads the three primary fields in order with advanced settings collapsed", async () => {
    window.history.replaceState(
      {},
      "",
      "/discovery?session=blue-mountain-tiger&signalingUrl=ws%3A%2F%2Flocalhost%3A28227",
    );
    await openPage();
    const form = screen
      .getByRole("button", { name: "Join session" })
      .closest("form")!;
    expect(
      [...form.querySelectorAll(":scope > label input")].map((input) =>
        input.getAttribute("aria-label"),
      ),
    ).toEqual(fieldNames.slice(0, 3));
    expect(screen.getByLabelText("Session name", { exact: true })).toHaveValue(
      "blue-mountain-tiger",
    );
    expect(
      screen.getByLabelText("Discovery service URL", { exact: true }),
    ).toHaveValue("ws://localhost:28227");
    expect(
      screen.getByRole("button", { name: "Connection settings" }),
    ).toHaveAttribute("aria-expanded", "false");
    expectFieldsDisabled(false);
  });

  it("loads one stable suggestion during Strict Mode effect replay", async () => {
    let resolveStrings!: (strings: string[]) => void;
    vi.mocked(fetchSessionStrings).mockImplementationOnce(
      () =>
        new Promise((resolve) => {
          resolveStrings = resolve;
        }),
    );
    render(
      <StrictMode>
        <ClientPage discoveryMode />
      </StrictMode>,
      { wrapper: HeadingProvider },
    );
    const input = screen.getByLabelText("Session name", { exact: true });
    expect(input).toHaveAttribute("placeholder", "");
    expect(fetchSessionStrings).toHaveBeenCalledTimes(1);
    await act(async () => resolveStrings(["quiet-river-otter"]));
    expect(input).toHaveAttribute("placeholder", "quiet-river-otter");
  });

  it("uses an API session string as a placeholder without changing the entered session", async () => {
    await openPage();
    const input = screen.getByLabelText("Session name", { exact: true });
    await waitFor(() =>
      expect(input).toHaveAttribute("placeholder", "quiet-river-otter"),
    );
    expect(fetchSessionStrings).toHaveBeenCalledWith(1);
    expect(input).toHaveValue("");
    fireEvent.change(input, { target: { value: "my-existing-session" } });
    expect(input).toHaveValue("my-existing-session");
  });

  it("passes edited discovery settings to the connection hook", async () => {
    await openPage();
    expandConnectionSettings();
    for (const [name, value] of Object.entries({
      "Discovery service URL": "ws://localhost:28227",
      "Session name": "  blue-mountain-tiger  ",
      "Session password": "session-secret",
      "Connection route": "relay",
      "STUN URLs": " stun:example.com:3478, , stun:backup.example.com:3478 ",
      "TURN URLs": " turn:relay.example.com:3478 ",
      "TURN username": "alice",
      "TURN password": "turn-secret",
    })) {
      fireEvent.change(screen.getByLabelText(name, { exact: true }), {
        target: { value },
      });
    }
    await userEvent.click(screen.getByRole("button", { name: "Join session" }));
    await waitFor(() => expect(backend.connect).toHaveBeenCalledOnce());
    expect(backend.connect).toHaveBeenCalledOnce();
    expect(backend.options?.discovery).toMatchObject({
      sessionName: "blue-mountain-tiger",
      password: "session-secret",
      signalingUrl: "ws://localhost:28227",
      iceTransportPolicy: "relay",
      turnUsername: "alice",
      turnCredential: "turn-secret",
      stunServers: ["stun:example.com:3478", "stun:backup.example.com:3478"],
      turnServers: ["turn:relay.example.com:3478"],
    });
  });

  it.each(["TURN username", "TURN password"])(
    "blocks submission when only %s is supplied",
    async (name) => {
      await openPage();
      expandConnectionSettings();
      fireEvent.change(screen.getByLabelText("Session name", { exact: true }), {
        target: { value: "blue-mountain-tiger" },
      });
      fireEvent.change(screen.getByLabelText(name, { exact: true }), {
        target: { value: "one-half" },
      });
      const button = screen.getByRole("button", { name: "Join session" });
      expect(button.closest("form")!.checkValidity()).toBe(false);
      await userEvent.click(button);
      expect(backend.connect).not.toHaveBeenCalled();
    },
  );

  it.each([
    ConnectionState.CONNECTING,
    ConnectionState.HANDSHAKE,
    ConnectionState.CONNECTED,
  ])(
    "locks connection settings while keeping rendering settings live in connection state %s",
    async (state) => {
      backend.state = state;
      await openPage();
      expandConnectionSettings();
      expectFieldsDisabled(true);
      expect(
        screen.getByRole("button", { name: "Join session" }),
      ).toBeDisabled();
      await userEvent.click(screen.getByRole("button", { name: "Settings" }));
      const slider = screen.getByRole("slider");
      expect(slider.closest(".settings-locked")).toBeNull();
      expect(slider).toBeEnabled();
      fireEvent.change(slider, { target: { value: "45" } });
      expect(slider).toHaveValue("45");
    },
  );

  it("locks during a pending join and restores editing after failure", async () => {
    let reject!: (reason: Error) => void;
    backend.connect.mockImplementation(
      () =>
        new Promise<void>((_, rejectPromise) => {
          reject = rejectPromise;
        }),
    );
    await openPage();
    fireEvent.change(screen.getByLabelText("Session name", { exact: true }), {
      target: { value: "blue-mountain-tiger" },
    });
    await userEvent.click(screen.getByRole("button", { name: "Join session" }));
    await waitFor(() => expect(backend.connect).toHaveBeenCalledOnce());
    expectFieldsDisabled(true);
    expect(screen.getByRole("button", { name: "Cancel" })).toBeEnabled();
    await act(async () => reject(new Error("Discovery unavailable")));
    expectFieldsDisabled(false);
    expect(
      screen.queryByRole("button", { name: "Cancel" }),
    ).not.toBeInTheDocument();
  });

  it("shows lock help only while disabled and unlocks after disconnect", async () => {
    backend.state = ConnectionState.CONNECTED;
    const view = await openPage();
    vi.useFakeTimers();
    const field = screen.getByLabelText("Discovery service URL", {
      exact: true,
    });
    fireEvent.mouseEnter(field.parentElement!);
    act(() => vi.advanceTimersByTime(400));
    expect(screen.getByText(LOCKED_SETTINGS_HELP)).toHaveTextContent(
      LOCKED_SETTINGS_HELP,
    );
    fireEvent.click(screen.getByRole("button", { name: "Disconnect" }));
    expect(backend.disconnect).toHaveBeenCalledOnce();
    expect(backend.stopWebcam).toHaveBeenCalled();
    backend.state = ConnectionState.DISCONNECTED;
    view.rerender(<ClientPage discoveryMode />);
    expectFieldsDisabled(false);
    fireEvent.mouseEnter(
      screen.getByLabelText("Discovery service URL", { exact: true })
        .parentElement!,
    );
    act(() => vi.advanceTimersByTime(400));
    expect(screen.queryByText(LOCKED_SETTINGS_HELP)).not.toBeInTheDocument();
  });

  it("keeps connection status in one place and displays backend errors", async () => {
    backend.status = "Connected over WebRTC (DTLS encrypted)";
    backend.error = "Session not found";
    backend.state = ConnectionState.ERROR;
    await openPage();
    expect(screen.getAllByText(backend.status)).toHaveLength(1);
    expect(screen.getByRole("alert")).toHaveTextContent("Session not found");
    expectFieldsDisabled(false);
  });

  it("places connected audio controls beside the discovery status", async () => {
    backend.state = ConnectionState.CONNECTED;
    backend.status = "Connected over WebRTC (DTLS encrypted)";
    await openPage();

    const status = screen.getByText(backend.status);
    const speakers = screen.getByRole("button", { name: "Enable speakers" });
    const microphone = screen.getByRole("button", {
      name: "Enable microphone",
    });

    expect(status.parentElement).toContainElement(speakers);
    expect(status.parentElement).toContainElement(microphone);
    expect(
      screen.getByRole("button", { name: "Settings" }).parentElement,
    ).not.toContainElement(speakers);
  });

  it("shows separate STUN and TURN URL guidance plus credential help", async () => {
    await openPage();
    expandConnectionSettings();
    const help = screen.getAllByRole("tooltip", { hidden: true });
    expect(
      help.some((node) =>
        node.textContent?.includes("Example: stun:stun.example.com:3478."),
      ),
    ).toBe(true);
    expect(
      help.some((node) => node.textContent?.includes("turn: or turns:")),
    ).toBe(true);
    expect(
      help.some((node) =>
        node.textContent?.includes(
          "Leave both TURN fields blank to use the credentials provided by the discovery service.",
        ),
      ),
    ).toBe(true);
    expect(screen.queryByText(LOCKED_SETTINGS_HELP)).not.toBeInTheDocument();
    expect(
      screen.getByLabelText("TURN password", { exact: true }),
    ).toHaveAttribute("type", "password");
  });
});

it("Connect persists intent, refresh reconnects once, and Disconnect clears it", async () => {
  history.replaceState({}, "", "/client");
  const first = render(<ClientPage />, { wrapper: HeadingProvider });
  await userEvent.click(screen.getByRole("button", { name: "Connect" }));
  await waitFor(() => expect(backend.connect).toHaveBeenCalledOnce());
  expect(new URLSearchParams(location.search).get("connect")).toBe("true");
  first.unmount();
  backend.connect.mockClear();
  const refreshed = render(<ClientPage />, { wrapper: HeadingProvider });
  await waitFor(() => expect(backend.connect).toHaveBeenCalledOnce());
  backend.state = ConnectionState.CONNECTED;
  refreshed.rerender(<ClientPage />);
  backend.disconnect.mockImplementationOnce(() => {
    backend.state = ConnectionState.DISCONNECTED;
    backend.status = "Disconnected";
    refreshed.rerender(<ClientPage />);
  });
  await userEvent.click(screen.getByRole("button", { name: "Disconnect" }));
  expect(new URLSearchParams(location.search).has("connect")).toBe(false);
  await new Promise((resolve) => setTimeout(resolve, 500));
  expect(backend.connect).toHaveBeenCalledOnce();
  expect(screen.getByRole("button", { name: "Connect" })).toBeEnabled();
  refreshed.unmount();
  backend.connect.mockClear();
  render(<ClientPage />, { wrapper: HeadingProvider });
  await act(async () => {});
  expect(backend.connect).not.toHaveBeenCalled();
});

it("a saved discovery session resumes through the renderer-ready path", async () => {
  history.replaceState(
    {},
    "",
    "/discovery?connect=true&session=blue-mountain-tiger",
  );
  await openPage();
  await waitFor(() => expect(backend.connect).toHaveBeenCalledOnce());
  expect(backend.options?.discovery?.sessionName).toBe("blue-mountain-tiger");
});

it("connect=false remains disconnected", async () => {
  history.replaceState({}, "", "/client?connect=false");
  render(<ClientPage />, { wrapper: HeadingProvider });
  await act(async () => {});
  expect(backend.connect).not.toHaveBeenCalled();
});

it.each([false, true])(
  "connect=true starts mode discovery=%s after renderer readiness",
  async (discoveryMode) => {
    history.replaceState(
      {},
      "",
      discoveryMode
        ? "/discovery?connect=true&session=blue-mountain-tiger"
        : "/client?connect=true",
    );
    render(<ClientPage discoveryMode={discoveryMode} />, {
      wrapper: HeadingProvider,
    });
    await waitFor(() => expect(backend.connect).toHaveBeenCalledOnce());
  },
);

it.each([false, true])(
  "connect=true URL navigation starts mode discovery=%s",
  async (discoveryMode) => {
    render(<ClientPage discoveryMode={discoveryMode} />, {
      wrapper: HeadingProvider,
    });
    await act(async () => {});
    expect(backend.connect).not.toHaveBeenCalled();
    act(() => {
      history.replaceState(
        {},
        "",
        discoveryMode
          ? "/discovery?connect=true&session=blue-mountain-tiger"
          : "/client?connect=true",
      );
      window.dispatchEvent(new PopStateEvent("popstate"));
    });
    await waitFor(() => expect(backend.connect).toHaveBeenCalledOnce());
  },
);

it.each([false, true])(
  "removing connect=true cancels pending startup for discovery=%s",
  async (discoveryMode) => {
    history.replaceState(
      {},
      "",
      discoveryMode
        ? "/discovery?connect=true&session=blue-mountain-tiger"
        : "/client?connect=true",
    );
    render(<ClientPage discoveryMode={discoveryMode} />, {
      wrapper: HeadingProvider,
    });
    act(() => {
      history.replaceState(
        {},
        "",
        discoveryMode
          ? "/discovery?connect=false&session=blue-mountain-tiger"
          : "/client?connect=false",
      );
      window.dispatchEvent(new PopStateEvent("popstate"));
    });
    await act(async () => {
      await new Promise((resolve) => setTimeout(resolve, 500));
    });
    expect(backend.connect).not.toHaveBeenCalled();
  },
);
