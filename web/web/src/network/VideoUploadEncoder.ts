import { VideoFrameClock } from "../../../packages/shared/src/hooks/videoFrameClock";
import { type UploadFeedback, UploadQuality } from "./UploadQuality";
import {
  videoUploadDimensions,
  type VideoUploadTarget,
} from "./VideoUploadTarget";
/** Browser HEVC/AVC upload encoder. ACIP carries self-contained Annex B access units. */
export interface VideoChunk {
  timestamp?: number;
  uploadGeneration?: number;
  flags: number;
  width: number;
  height: number;
  data: Uint8Array;
}

export type CompressedVideoEncoding = "hevc" | "h264";
type AnnexBConfig = VideoEncoderConfig & {
  hevc?: { format: "annexb" };
  avc?: { format: "annexb" };
};

export class VideoUploadEncoder {
  private encoder: VideoEncoder | null = null;
  private config: AnnexBConfig | null = null;
  private frameCount = 0;
  private generation = 0;
  private uploadGeneration = 0;
  private failure: Error | null = null;
  private resizing = false;
  private quality = new UploadQuality();
  private feedback: UploadFeedback = { bufferedBytes: 0 };
  private frameClock = new VideoFrameClock();
  private ceilingFps = 30;
  private scaleCanvas: OffscreenCanvas | null = null;
  private rejectedConfigs = new Set<string>();

  private configurationKey(
    width: number,
    height: number,
    fps: number,
    bitrate: number,
  ): string {
    return `${width}:${height}:${fps}:${bitrate}`;
  }

  private rejectConfiguration(key: string): void {
    if (this.rejectedConfigs.size >= 64) {
      this.rejectedConfigs.delete(this.rejectedConfigs.values().next().value!);
    }
    this.rejectedConfigs.add(key);
  }

  observeTransport(feedback: UploadFeedback): void {
    this.feedback = feedback;
    this.quality.sample(
      performance.now(),
      feedback,
      this.encoder?.encodeQueueSize ?? 0,
    );
  }

  get qualityStatus() {
    return { ...this.config, reason: this.quality.reason };
  }

  constructor(
    private output: (chunk: VideoChunk) => void,
    readonly codec: CompressedVideoEncoding = "hevc",
  ) {}

  get label(): string {
    return this.codec === "hevc" ? "HEVC" : "H.264";
  }

  static isSupported(): boolean {
    return (
      typeof VideoEncoder !== "undefined" && typeof VideoFrame !== "undefined"
    );
  }

  static configuration(
    codec: CompressedVideoEncoding,
    width: number,
    height: number,
    fps: number,
  ): AnnexBConfig {
    // HEVC Main / AVC constrained baseline, 8-bit 4:2:0. Probe the exact configuration used to encode.
    return {
      codec: codec === "hevc" ? "hev1.1.6.L120.B0" : "avc1.42E01F",
      width,
      height,
      framerate: fps,
      bitrate: UploadQuality.bitrateCeiling(width, height, fps),
      latencyMode: "realtime",
      // Let the browser use a software codec when hardware acceleration is
      // unavailable; raw frames can overwhelm a relayed connection.
      hardwareAcceleration: "no-preference",
      ...(codec === "hevc"
        ? { hevc: { format: "annexb" as const } }
        : { avc: { format: "annexb" as const } }),
    };
  }

  static async supports(config: AnnexBConfig): Promise<boolean> {
    if (!VideoUploadEncoder.isSupported()) return false;
    let supported = false;
    try {
      const result = await VideoEncoder.isConfigSupported(config);
      supported =
        result.supported === true &&
        (result.config as AnnexBConfig)[config.hevc ? "hevc" : "avc"]
          ?.format === "annexb";
    } catch {
      /* Unsupported codec/configuration is reported below. */
    }
    return supported;
  }

  async initialize(width: number, height: number, fps: number): Promise<void> {
    this.destroy();
    this.rejectedConfigs.clear();
    this.ceilingFps = fps;
    this.quality = new UploadQuality();
    this.feedback = { bufferedBytes: 0 };
    this.quality.sample(performance.now(), this.feedback);
    this.frameClock = new VideoFrameClock();
    return this.configure(width, height, fps);
  }

  private async configure(
    width: number,
    height: number,
    fps: number,
    bitrate?: number,
    adaptive = false,
    uploadGeneration = 0,
  ): Promise<void> {
    const generation = this.generation;
    if (!VideoUploadEncoder.isSupported()) {
      throw new Error(
        `${this.label} encoding is unsupported: WebCodecs VideoEncoder is unavailable. Use ?codec=raw.`,
      );
    }
    let config = VideoUploadEncoder.configuration(
      this.codec,
      width,
      height,
      fps,
    );
    if (bitrate !== undefined) config.bitrate = bitrate;
    const key = this.configurationKey(width, height, fps, config.bitrate!);
    const supported =
      !this.rejectedConfigs.has(key) &&
      (await VideoUploadEncoder.supports(config));
    if (generation !== this.generation) return;
    if (!supported) {
      if (!adaptive) {
        throw new Error(
          `${this.label} encoding is unsupported by this browser/device for the requested video size and frame rate. Use ?codec=raw.`,
        );
      }
      this.rejectConfiguration(key);
      if (!this.config || uploadGeneration === this.uploadGeneration) return;
      // Some codecs reject small tiles. Fence the upload using the known-good
      // configuration and let the server finish the resize in that case.
      config = this.config;
    }
    // The old encoder remains authoritative until a supported replacement has
    // configured successfully. Its output keeps its original dimensions.
    const nextGeneration = generation + 1;
    let firstOutput = true;
    const candidate = new VideoEncoder({
      output: (chunk) => {
        if (
          nextGeneration !== this.generation ||
          this.encoder !== candidate ||
          this.failure
        ) {
          return;
        }
        try {
          const data = new Uint8Array(chunk.byteLength);
          chunk.copyTo(data);
          // Unknown WebCodecs dictionary members can be silently ignored. Never
          // send length-prefixed video without its out-of-band decoder config.
          if (
            !(
              data[0] === 0 &&
              data[1] === 0 &&
              (data[2] === 1 || (data[2] === 0 && data[3] === 1))
            )
          ) {
            throw new Error(
              `Browser did not produce ${this.label} Annex B video. Use ?codec=raw.`,
            );
          }
          this.output({
            timestamp: chunk.timestamp,
            ...(uploadGeneration ? { uploadGeneration } : {}),
            flags: (chunk.type === "key" ? 1 : 0) | (firstOutput ? 2 : 0),
            width: config.width!,
            height: config.height!,
            data,
          });
          firstOutput = false;
        } catch (error) {
          this.failure =
            error instanceof Error ? error : new Error(String(error));
        }
      },
      error: (error) => {
        if (nextGeneration === this.generation && this.encoder === candidate) {
          this.failure = error;
        }
      },
    });
    try {
      candidate.configure(config);
    } catch (error) {
      if (candidate.state !== "closed") candidate.close();
      if (adaptive) {
        this.rejectConfiguration(key);
        return;
      }
      throw new Error(
        `${this.label} encoder initialization failed: ${String(error)} Use ?codec=raw.`,
        { cause: error },
      );
    }
    this.destroy();
    this.encoder = candidate;
    this.uploadGeneration = uploadGeneration;
    this.config = config;
    this.failure = null;
    this.frameCount = 0;
    this.frameClock = new VideoFrameClock();
  }

  encode(
    frame: VideoFrame,
    fps = this.ceilingFps,
    forceKeyframe = false,
    uploadTarget?: VideoUploadTarget,
  ): void {
    if (this.failure) throw this.failure;
    if (!this.encoder || !this.config) return;
    const now = performance.now();
    this.quality.sample(now, this.feedback, this.encoder.encodeQueueSize);
    const source = videoUploadDimensions(
      frame.displayWidth,
      frame.displayHeight,
      uploadTarget,
    );
    const uploadGeneration = uploadTarget?.generation ?? 0;
    let target = this.quality.target(source.width, source.height, fps);
    // Avoid bitrate-only restart/keyframe churn for small recovery steps.
    // Always apply the ceiling when recovered, even below the relative threshold.
    const bitrateShift =
      Math.abs(target.bitrate - this.config.bitrate!) / this.config.bitrate!;
    const atCeiling =
      target.bitrate ===
      UploadQuality.bitrateCeiling(source.width, source.height, fps);
    const key = this.configurationKey(
      target.width,
      target.height,
      target.fps,
      target.bitrate,
    );
    const settingsChanged =
      target.width !== this.config.width ||
      target.height !== this.config.height ||
      target.fps !== this.config.framerate ||
      (target.bitrate !== this.config.bitrate &&
        (bitrateShift >= 0.25 || atCeiling));
    if (
      !this.resizing &&
      (uploadGeneration !== this.uploadGeneration ||
        (settingsChanged && !this.rejectedConfigs.has(key)))
    ) {
      this.resizing = true;
      // Recreate instead of relabeling pending output with the new dimensions.
      void this.configure(
        target.width,
        target.height,
        target.fps,
        target.bitrate,
        true,
        uploadGeneration,
      )
        .catch((error: unknown) => {
          this.failure =
            error instanceof Error ? error : new Error(String(error));
        })
        .finally(() => {
          this.resizing = false;
        });
    }
    // Continue at the active settings while probing, or after a rejected tier.
    target = {
      width: this.config.width!,
      height: this.config.height!,
      fps: this.config.framerate!,
      bitrate: this.config.bitrate!,
    };
    if (this.encoder.encodeQueueSize >= 2) return;
    if (!this.frameClock.accept(now / 1000, 1000 / target.fps)) return;
    let scaled: VideoFrame | null = null;
    try {
      if (
        target.width !== frame.displayWidth ||
        target.height !== frame.displayHeight
      ) {
        this.scaleCanvas ??= new OffscreenCanvas(target.width, target.height);
        this.scaleCanvas.width = target.width;
        this.scaleCanvas.height = target.height;
        const context = this.scaleCanvas.getContext("2d");
        if (!context) throw new Error("Upload scaling canvas is unavailable");
        context.drawImage(frame, 0, 0, target.width, target.height);
        scaled = new VideoFrame(this.scaleCanvas, {
          timestamp: frame.timestamp,
        });
      }
      this.encoder.encode(scaled ?? frame, {
        keyFrame: forceKeyframe || this.frameCount % 60 === 0,
      });
    } finally {
      scaled?.close();
    }
    this.frameCount++;
  }

  destroy(): void {
    this.generation++;
    if (this.encoder && this.encoder.state !== "closed") this.encoder.close();
    this.encoder = null;
    this.config = null;
  }
}
