import { saveMicrophoneLayout } from "@ascii-chat/shared/devices/microphoneLayout";
import { afterEach, beforeEach, describe, expect, it, vi } from "vite-plus/test";
import { AudioCapture } from "../../src/audio/AudioCapture";
import { AudioPipeline } from "../../src/audio/AudioPipeline";
import { AVState } from "../../src/wasm/AVState";
import { PacketType } from "../../src/wasm/client";

vi.mock("ascii-chat/network/client", () => ({
  getClientModule: () => ({}),
  PacketType: { AUDIO_BATCH: 4, AUDIO_OPUS_BATCH: 5 },
}));
// Host resource tests isolate the C boundary; native and browser integration tests
// exercise the actual shared state machine.
vi.mock("../../src/wasm/AVState", () => ({
  AVState: class {
    generation = 0;
    active = false;
    pending = false;
    begin() {
      if (this.active || this.pending) return 0;
      this.pending = true;
      return ++this.generation;
    }
    current(token: number) {
      return token === this.generation && (this.pending || this.active);
    }
    complete(token: number) {
      if (!this.current(token)) return false;
      this.pending = false;
      return (this.active = true);
    }
    stop(release: () => void) {
      this.active = this.pending = false;
      release();
    }
    dispose() {}
  },
}));
vi.mock("../../src/audio/AudioCapture", () => ({
  AudioCapture: {
    create: vi.fn(async (_context, options) => {
      processor.onaudioprocess = (event: AudioProcessingEvent) => {
        const input = event.inputBuffer.getChannelData(0);
        for (let offset = 0; offset + 960 <= input.length; offset += 960) {
          const payload = new Uint8Array(21);
          const view = new DataView(payload.buffer);
          view.setUint32(0, 48000);
          view.setUint32(4, 20);
          view.setUint32(8, 1);
          view.setUint16(16, 3);
          payload.set([1, 2, 3], 18);
          options.onFrame(
            payload,
            Float32Array.from(
              { length: 1920 },
              (_, i) => input[offset + Math.floor(i / 2)] ?? 0,
            ),
          );
        }
      };
      return {
        node: processor,
        close: () => {
          processor.onaudioprocess = null;
        },
      };
    }),
  },
}));
vi.mock("../../src/audio/OpusEncoder", () => ({
  OpusEncoder: class {
    init = vi.fn().mockResolvedValue(undefined);
    encode = vi.fn(() => new Uint8Array([1, 2, 3]));
    decode = vi.fn(() => new Int16Array(1920).fill(8192));
    cleanup = vi.fn();
  },
}));

const node = () => ({ connect: vi.fn(), disconnect: vi.fn() });
let processor: ReturnType<typeof node> & {
  onaudioprocess: ((event: AudioProcessingEvent) => void) | null;
};
let start: ReturnType<typeof vi.fn>;
let stopTrack: ReturnType<typeof vi.fn>;
let getUserMedia: ReturnType<typeof vi.fn>;
let recordingBus: ReturnType<typeof node> & { stream: MediaStream };
let captureSources: ReturnType<typeof node>[];
let playbackSources: ReturnType<typeof node>[];

beforeEach(() => {
  saveMicrophoneLayout({ channels: 1, firstChannel: 0 });
  captureSources = [];
  playbackSources = [];
  recordingBus = {
    ...node(),
    stream: { getTracks: () => [] } as unknown as MediaStream,
  };
  processor = { ...node(), onaudioprocess: null };
  start = vi.fn();
  stopTrack = vi.fn();
  getUserMedia = vi.fn().mockResolvedValue({
    getTracks: () => [{ stop: stopTrack }],
  });
  vi.stubGlobal("navigator", { mediaDevices: { getUserMedia } });
  vi.stubGlobal(
    "AudioContext",
    class {
      currentTime = 0;
      state = "running";
      destination = {};
      resume = vi.fn().mockResolvedValue(undefined);
      close = vi.fn().mockResolvedValue(undefined);
      createMediaStreamSource = () => {
        const source = node();
        captureSources.push(source);
        return source;
      };
      createMediaStreamDestination = () => recordingBus;
      createScriptProcessor = () => processor;
      createGain = () => ({ ...node(), gain: { value: 1 } });
      createBuffer = (_channels: number, length: number, rate: number) => ({
        duration: length / rate,
        getChannelData: () => new Float32Array(length),
      });
      createBufferSource = () => {
        const source = { ...node(), start, stop: vi.fn() };
        playbackSources.push(source);
        return source;
      };
    },
  );
});
afterEach(() => vi.unstubAllGlobals());

describe("AudioPipeline", () => {
  it("reacquires a microphone when its layout changes during startup", async () => {
    let grant!: (stream: unknown) => void;
    const oldStop = vi.fn();
    getUserMedia.mockImplementationOnce(
      () =>
        new Promise((resolve) => {
          grant = resolve;
        }),
    );
    const pipeline = new AudioPipeline({ localOnly: true });
    const starting = pipeline.startCapture();
    await vi.waitFor(() => expect(getUserMedia).toHaveBeenCalledOnce());
    saveMicrophoneLayout({ channels: 2, firstChannel: 2 });
    await pipeline.replaceMicrophone("");
    grant({ getTracks: () => [{ stop: oldStop }] });
    await starting;
    expect(oldStop).toHaveBeenCalledOnce();
    expect(getUserMedia).toHaveBeenCalledTimes(2);
    expect(getUserMedia).toHaveBeenLastCalledWith(
      expect.objectContaining({
        audio: expect.objectContaining({ channelCount: { ideal: 4 } }),
      }),
    );
    expect(pipeline.captureActive).toBe(true);
    pipeline.close();
  });

  it("keeps the current microphone running when a replacement processor fails", async () => {
    const pipeline = new AudioPipeline({ localOnly: true });
    await pipeline.startCapture();
    const oldSource = captureSources[0]!;
    const nextStop = vi.fn();
    getUserMedia.mockResolvedValueOnce({
      getTracks: () => [{ stop: nextStop }],
    });
    vi.mocked(AudioCapture.create).mockRejectedValueOnce(
      new Error("processor unavailable"),
    );
    await expect(pipeline.replaceMicrophone("")).rejects.toThrow(
      "processor unavailable",
    );
    expect(nextStop).toHaveBeenCalledOnce();
    expect(stopTrack).not.toHaveBeenCalled();
    expect(oldSource.disconnect).not.toHaveBeenCalled();
    expect(pipeline.captureActive).toBe(true);
    pipeline.close();
  });

  it("switches to a prepared replacement before stopping the old microphone", async () => {
    const pipeline = new AudioPipeline({ localOnly: true });
    await pipeline.startCapture();
    const oldSource = captureSources[0]!;
    const nextStop = vi.fn();
    const nextProcessor = { node: node(), close: vi.fn() };
    getUserMedia.mockResolvedValueOnce({
      getTracks: () => [{ stop: nextStop }],
    });
    vi.mocked(AudioCapture.create).mockResolvedValueOnce(
      nextProcessor as unknown as AudioCapture,
    );
    await pipeline.replaceMicrophone("");
    expect(captureSources[1]!.connect).toHaveBeenCalledWith(nextProcessor.node);
    expect(oldSource.disconnect).toHaveBeenCalledOnce();
    expect(stopTrack).toHaveBeenCalledOnce();
    expect(nextStop).not.toHaveBeenCalled();
    expect(pipeline.captureActive).toBe(true);
    pipeline.close();
    expect(nextProcessor.close).toHaveBeenCalledOnce();
    expect(nextStop).toHaveBeenCalledOnce();
  });
  it("records decoded peer audio with speakers disabled without acquiring a microphone", async () => {
    const pipeline = new AudioPipeline();
    expect(await pipeline.startRecording()).toBe(recordingBus.stream);
    expect(getUserMedia).not.toHaveBeenCalled();
    const packet = new Uint8Array(16 + 960 * 4);
    const view = new DataView(packet.buffer);
    view.setUint32(4, 960, true);
    view.setUint32(8, 48000, true);
    view.setUint32(12, 1, true);
    for (let i = 0; i < 960; i++) view.setFloat32(16 + i * 4, 0.1, true);
    pipeline.playPacket(PacketType.AUDIO_BATCH, packet);
    expect(playbackSources).toHaveLength(1);
    expect(playbackSources[0]!.connect).toHaveBeenCalledWith(recordingBus);
    pipeline.disablePlayback();
    pipeline.playPacket(PacketType.AUDIO_BATCH, packet);
    expect(playbackSources).toHaveLength(2);
    pipeline.stopRecording();
    pipeline.playPacket(PacketType.AUDIO_BATCH, packet);
    expect(playbackSources).toHaveLength(2);
    pipeline.close();
  });

  it("taps the existing microphone once, survives microphone stop, and never monitors it", async () => {
    const pipeline = new AudioPipeline({ localOnly: true });
    await pipeline.startCapture();
    const source = captureSources[0]!;
    await pipeline.startRecording();
    await pipeline.startRecording();
    expect(source.connect).not.toHaveBeenCalledWith(recordingBus);
    expect(
      processor.connect.mock.calls.filter(
        ([target]) => target === recordingBus,
      ),
    ).toHaveLength(1);
    expect(processor.connect).toHaveBeenCalledWith(recordingBus, 1);
    expect(getUserMedia).toHaveBeenCalledOnce();
    pipeline.stopRecording();
    expect(stopTrack).not.toHaveBeenCalled();
    expect(processor.disconnect).toHaveBeenCalledWith(recordingBus, 1);
    await pipeline.startRecording();
    pipeline.stopCapture();
    expect(stopTrack).toHaveBeenCalledOnce();
    pipeline.stopRecording();
    pipeline.close();
  });
  it("does not recreate audio resources after close", async () => {
    const pipeline = new AudioPipeline({ localOnly: true });
    pipeline.close();
    await expect(pipeline.enablePlayback()).rejects.toThrow("closed");
    await expect(
      pipeline.setDisplayStream({
        getAudioTracks: () => [{ readyState: "live" }],
      } as unknown as MediaStream),
    ).rejects.toThrow("closed");
    await pipeline.setDisplayStream(null);
    expect(getUserMedia).not.toHaveBeenCalled();
  });
  it("keeps one microphone and preserves display capture when the microphone stops", async () => {
    vi.stubGlobal(
      "MediaStream",
      class {
        constructor(private tracks: MediaStreamTrack[]) {}
        getAudioTracks() {
          return this.tracks;
        }
      },
    );
    const displayTrack = { readyState: "live", stop: vi.fn() };
    const display = {
      getAudioTracks: () => [displayTrack],
    } as unknown as MediaStream;
    const send = vi.fn();
    const pipeline = new AudioPipeline({ onAudioData: send });
    await pipeline.startCapture();
    await pipeline.setDisplayStream(display);
    expect(getUserMedia).toHaveBeenCalledOnce();
    pipeline.stopCapture();
    expect(stopTrack).toHaveBeenCalledOnce();
    expect(processor.onaudioprocess).not.toBeNull();
    processor.onaudioprocess!({
      inputBuffer: { getChannelData: () => new Float32Array(1920).fill(0.15) },
    } as unknown as AudioProcessingEvent);
    expect(send).toHaveBeenCalledTimes(2);
    expect(start).not.toHaveBeenCalled();
    await pipeline.setDisplayStream(null);
    expect(processor.onaudioprocess).toBeNull();
    pipeline.close();
    expect(displayTrack.stop).not.toHaveBeenCalled();
  });

  it("preserves a microphone starting while display replacement retires its processor", async () => {
    vi.stubGlobal(
      "MediaStream",
      class {
        constructor(private tracks: MediaStreamTrack[]) {}
        getAudioTracks() {
          return this.tracks;
        }
      },
    );
    type Capture = Awaited<ReturnType<typeof AudioCapture.create>>;
    let firstReady!: (capture: Capture) => void;
    let secondReady!: (capture: Capture) => void;
    const retired = { node: node(), close: vi.fn() } as unknown as Capture;
    const replacement = { node: node(), close: vi.fn() } as unknown as Capture;
    const create = vi.mocked(AudioCapture.create);
    create.mockImplementationOnce(
      () =>
        new Promise((resolve) => {
          firstReady = resolve;
        }),
    );
    create.mockImplementationOnce(
      () =>
        new Promise((resolve) => {
          secondReady = resolve;
        }),
    );
    const pipeline = new AudioPipeline();
    const started = pipeline.startCapture().then(
      () => true,
      () => false,
    );
    await vi.waitFor(() => expect(create).toHaveBeenCalledTimes(1));
    const display = pipeline.setDisplayStream({
      getAudioTracks: () => [{ readyState: "live", stop: vi.fn() }],
    } as unknown as MediaStream);
    await vi.waitFor(() => expect(create).toHaveBeenCalledTimes(2));
    firstReady(retired);
    await vi.waitFor(() => expect(retired.close).toHaveBeenCalledOnce());
    secondReady(replacement);
    await display;
    expect(await started).toBe(true);
    expect(pipeline.captureActive).toBe(true);
    expect(getUserMedia).toHaveBeenCalledOnce();
    expect(stopTrack).not.toHaveBeenCalled();
    pipeline.close();
  });

  it("retains capture bypass after display audio stops", async () => {
    vi.stubGlobal(
      "MediaStream",
      class {
        constructor(private tracks: MediaStreamTrack[]) {}
        getAudioTracks() {
          return this.tracks;
        }
      },
    );
    const pipeline = new AudioPipeline();
    const create = vi.mocked(AudioCapture.create);
    await pipeline.startCapture();
    expect(create.mock.calls.at(-1)![1].bypass).toBe(true);
    await pipeline.setDisplayStream({
      getAudioTracks: () => [{ readyState: "live", stop: vi.fn() }],
    } as unknown as MediaStream);
    expect(create.mock.calls.at(-1)![1].bypass).toBe(true);
    expect(create.mock.calls.at(-1)![1].media).toBe(true);
    await pipeline.setDisplayStream(null);
    expect(create.mock.calls.at(-1)![1].bypass).toBe(true);
    expect(pipeline.captureActive).toBe(true);
    expect(getUserMedia).toHaveBeenCalledOnce();
    expect(stopTrack).not.toHaveBeenCalled();
    pipeline.close();
  });

  it("replaces display inputs without acquiring or stopping a microphone or owning display tracks", async () => {
    vi.stubGlobal(
      "MediaStream",
      class {
        constructor(private tracks: MediaStreamTrack[]) {}
        getAudioTracks() {
          return this.tracks;
        }
      },
    );
    const track = () => ({ readyState: "live", stop: vi.fn() });
    const first = track(),
      second = track();
    const pipeline = new AudioPipeline({ localOnly: true });
    await pipeline.setDisplayStream({
      getAudioTracks: () => [first],
    } as unknown as MediaStream);
    await pipeline.setDisplayStream({
      getAudioTracks: () => [second],
    } as unknown as MediaStream);
    await pipeline.enablePlayback();
    expect(getUserMedia).not.toHaveBeenCalled();
    expect(start).not.toHaveBeenCalled();
    pipeline.close();
    expect(first.stop).not.toHaveBeenCalled();
    expect(second.stop).not.toHaveBeenCalled();
    expect(processor.onaudioprocess).toBeNull();
  });

  it("rejects state startup errors without throwing synchronously and permits retry", async () => {
    const pipeline = new AudioPipeline({ onAudioData: vi.fn() });
    const begin = vi
      .spyOn(AVState.prototype, "begin")
      .mockImplementationOnce(() => {
        throw new Error("Initialize the client before capture");
      });
    try {
      const pending = pipeline.startCapture();
      expect(pending).toBeInstanceOf(Promise);
      await expect(pending).rejects.toThrow(
        "Initialize the client before capture",
      );
      expect(getUserMedia).not.toHaveBeenCalled();
      expect(pipeline.captureActive).toBe(false);
      await pipeline.startCapture();
      expect(pipeline.captureActive).toBe(true);
    } finally {
      begin.mockRestore();
      pipeline.close();
    }
  });

  it("keeps microphone capture independent from speaker playback", async () => {
    const send = vi.fn();
    const pipeline = new AudioPipeline({ onAudioData: send });
    await pipeline.startCapture();
    const payload = new Uint8Array(21);
    const header = new DataView(payload.buffer);
    header.setUint32(0, 48000);
    header.setUint32(4, 20);
    header.setUint32(8, 1);
    header.setUint16(16, 3);
    pipeline.playPacket(PacketType.AUDIO_OPUS_BATCH, payload);
    expect(start).not.toHaveBeenCalled();
    await pipeline.enablePlayback();
    pipeline.playPacket(PacketType.AUDIO_OPUS_BATCH, payload);
    expect(start).toHaveBeenCalledOnce();
    pipeline.disablePlayback();
    pipeline.playPacket(PacketType.AUDIO_OPUS_BATCH, payload);
    expect(start).toHaveBeenCalledOnce();
    expect(stopTrack).not.toHaveBeenCalled();
    processor.onaudioprocess!({
      inputBuffer: { getChannelData: () => new Float32Array(2048).fill(0.25) },
    } as unknown as AudioProcessingEvent);
    expect(send).toHaveBeenCalled();
    pipeline.close();
  });

  it("requests browser AEC without duplicate denoising or gain control", async () => {
    const send = vi.fn();
    const pipeline = new AudioPipeline({ onAudioData: send });
    await pipeline.startCapture();
    expect(getUserMedia).toHaveBeenCalledWith({
      audio: {
        channelCount: { ideal: 1 },
        sampleRate: 48000,
        echoCancellation: true,
        noiseSuppression: false,
        autoGainControl: false,
      },
      video: false,
    });
    processor.onaudioprocess!({
      inputBuffer: { getChannelData: () => new Float32Array(2048).fill(0.25) },
    } as unknown as AudioProcessingEvent);
    expect(send).toHaveBeenCalledTimes(2);
    const payload = send.mock.calls[0]![0] as Uint8Array;
    const header = new DataView(payload.buffer);
    expect(header.getUint32(0)).toBe(48000);
    expect(header.getUint32(4)).toBe(20);
    expect(header.getUint32(8)).toBe(1);
    expect(header.getUint16(16)).toBe(3);
    expect(Array.from(payload.slice(18))).toEqual([1, 2, 3]);
    pipeline.close();
    expect(stopTrack).toHaveBeenCalledOnce();
    expect(processor.onaudioprocess).toBeNull();
  });

  it("plays valid Opus packets and rejects truncated frames", async () => {
    const pipeline = new AudioPipeline();
    await pipeline.enablePlayback();
    const payload = new Uint8Array(21);
    const header = new DataView(payload.buffer);
    header.setUint32(0, 48000);
    header.setUint32(4, 20);
    header.setUint32(8, 1);
    header.setUint16(16, 3);
    pipeline.playPacket(PacketType.AUDIO_OPUS_BATCH, payload);
    expect(start).toHaveBeenCalledWith(0.04);
    pipeline.playPacket(PacketType.AUDIO_OPUS_BATCH, payload);
    expect(start).toHaveBeenLastCalledWith(0.06);
    expect(() => pipeline.playPacket(PacketType.AUDIO_OPUS_BATCH, payload.slice(0, 20))).toThrow(
      "Truncated Opus frame",
    );
    pipeline.close();
  });

  it("decodes remote audio for captions with speakers and microphone off", async () => {
    const pipeline = new AudioPipeline();
    const caption = vi.fn();
    await pipeline.setRemoteCaptionTap(caption);
    const payload = new Uint8Array(21);
    const header = new DataView(payload.buffer);
    header.setUint32(0, 48000);
    header.setUint32(4, 20);
    header.setUint32(8, 1);
    header.setUint16(16, 3);
    pipeline.playPacket(PacketType.AUDIO_OPUS_BATCH, payload);
    expect(caption).toHaveBeenCalledWith(new Float32Array(1920).fill(0.25), 2, 48000);
    expect(playbackSources).toHaveLength(0);
    expect(getUserMedia).not.toHaveBeenCalled();
    await pipeline.setRemoteCaptionTap(null);
    pipeline.playPacket(PacketType.AUDIO_OPUS_BATCH, payload);
    expect(caption).toHaveBeenCalledOnce();
    pipeline.close();
  });

  it("stops a microphone granted after capture was cancelled", async () => {
    let grant!: (stream: unknown) => void;
    getUserMedia.mockImplementation(
      () =>
        new Promise((resolve) => {
          grant = resolve;
        }),
    );
    const pipeline = new AudioPipeline();
    const pending = pipeline.startCapture();
    await vi.waitFor(() => expect(getUserMedia).toHaveBeenCalledOnce());
    pipeline.close();
    grant({ getTracks: () => [{ stop: stopTrack }] });
    await pending;
    expect(stopTrack).toHaveBeenCalledOnce();
    expect(processor.onaudioprocess).toBeNull();
  });
  it("does not create duplicate microphone streams on repeated start", async () => {
    const pipeline = new AudioPipeline();
    await Promise.all([pipeline.startCapture(), pipeline.startCapture()]);
    await pipeline.startCapture();
    expect(getUserMedia).toHaveBeenCalledOnce();
    pipeline.stopCapture();
    await pipeline.startCapture();
    expect(getUserMedia).toHaveBeenCalledTimes(2);
    pipeline.close();
    expect(stopTrack).toHaveBeenCalledTimes(2);
  });

  it.each([false, true])(
    "queues a cancelled startup restart (cancel again: %s)",
    async (cancelAgain) => {
      let grant!: (stream: unknown) => void;
      getUserMedia.mockImplementationOnce(
        () =>
          new Promise((resolve) => {
            grant = resolve;
          }),
      );
      const pipeline = new AudioPipeline();
      const first = pipeline.startCapture();
      await vi.waitFor(() => expect(getUserMedia).toHaveBeenCalledOnce());
      pipeline.stopCapture();
      const restart = pipeline.startCapture();
      expect(pipeline.startCapture()).toBe(restart);
      if (cancelAgain) pipeline.stopCapture();
      grant({ getTracks: () => [{ stop: stopTrack }] });
      await Promise.all([first, restart]);
      expect(pipeline.captureActive).toBe(!cancelAgain);
      expect(getUserMedia).toHaveBeenCalledTimes(cancelAgain ? 1 : 2);
      expect(stopTrack).toHaveBeenCalledOnce();
      pipeline.close();
    },
  );

  it("cleans partial capture after node creation fails and permits retry", async () => {
    const pipeline = new AudioPipeline();
    await pipeline.enablePlayback();
    // Our device stub installs methods on the context instance.
    const context = (pipeline as unknown as { context: AudioContext }).context;
    const create = context.createMediaStreamSource;
    context.createMediaStreamSource = () => {
      throw new Error("node startup failed");
    };
    await expect(pipeline.startCapture()).rejects.toThrow(
      "node startup failed",
    );
    expect(stopTrack).toHaveBeenCalledOnce();
    context.createMediaStreamSource = create;
    await pipeline.startCapture();
    pipeline.close();
    expect(stopTrack).toHaveBeenCalledTimes(2);
  });

  it("reports denied capture and allows a subsequent successful start", async () => {
    const pipeline = new AudioPipeline();
    getUserMedia.mockRejectedValueOnce(new Error("permission denied"));
    await expect(pipeline.startCapture()).rejects.toThrow("permission denied");
    await pipeline.startCapture();
    pipeline.close();
    expect(stopTrack).toHaveBeenCalledOnce();
  });
});

it("retains a file tap across pause/seek and rolls back a failed replacement", async () => {
  class Track extends EventTarget {
    readyState = "live";
    stop = vi.fn();
  }
  class Stream extends EventTarget {
    constructor(public tracks: Track[] = []) {
      super();
    }
    getAudioTracks() {
      return this.tracks;
    }
    getTracks() {
      return this.tracks;
    }
  }
  vi.stubGlobal("MediaStream", Stream);
  const pipeline = new AudioPipeline();
  await pipeline.startRecording();
  const track = new Track();
  const stream = new Stream([track]);
  const element = Object.assign(document.createElement("audio"), {
    captureStream: vi.fn(() => stream),
  });
  pipeline.setRecordingMedia(element);
  const original = captureSources.at(-1)!;
  element.dispatchEvent(new Event("pause"));
  element.dispatchEvent(new Event("seeking"));
  pipeline.setRecordingMedia(element);
  expect(element.captureStream).toHaveBeenCalledOnce();
  expect(track.stop).not.toHaveBeenCalled();
  expect(original.disconnect).not.toHaveBeenCalled();
  const rejected = Object.assign(document.createElement("video"), {
    captureStream: () => {
      throw new Error("capture failed");
    },
  });
  expect(() => pipeline.setRecordingMedia(rejected)).toThrow("capture failed");
  expect(track.stop).not.toHaveBeenCalled();
  expect(original.disconnect).not.toHaveBeenCalled();
  const replacement = new Track();
  stream.tracks = [replacement];
  stream.dispatchEvent(new Event("addtrack"));
  expect(original.disconnect).toHaveBeenCalledOnce();
  expect(captureSources.at(-1)!.connect).toHaveBeenCalledWith(recordingBus);
  pipeline.setRecordingMedia(null);
  expect(replacement.stop).toHaveBeenCalledOnce();
  pipeline.close();
});
