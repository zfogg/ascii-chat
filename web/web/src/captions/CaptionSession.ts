import type { ClientLikeKind } from "@ascii-chat/shared/wasm";
import type { CaptionReply, CaptionRequest } from "./caption.worker";
import { captionBacklogSeconds } from "./CaptionAudio";

const captionDisplayLimit = 512;

type Stream = { samples: Float32Array; channels: number; rate: number };

/** At most one message is in flight, and paused inference cannot grow the send queue. */
export class CaptionSession {
  private worker: Worker;
  private ready = false;
  private busy = false;
  private epoch = 1;
  private reset = true;
  private finishing = false;
  private queue: Stream[] = [];
  private queuedSeconds = 0;
  private confirmedText = "";
  private textBeforeGap = "";

  constructor(
    kind: ClientLikeKind,
    language: string,
    private callbacks: { text(value: string): void; ready(): void; error(message: string): void },
  ) {
    this.worker = new Worker(new URL("./caption.worker.ts", import.meta.url), { type: "module" });
    this.worker.onmessage = ({ data }: MessageEvent<CaptionReply>) => {
      if (data.type === "error") this.callbacks.error(data.message);
      else if (data.type === "ready") {
        this.ready = true;
        this.callbacks.ready();
      } else {
        this.busy = false;
        if (data.epoch === this.epoch && data.text) {
          const parts = [this.textBeforeGap, data.text.trimStart()].filter(Boolean);
          const merged = parts.join(" ");
          const confirmed = merged.length > captionDisplayLimit
            ? Array.from(merged).slice(-captionDisplayLimit).join("")
            : merged;
          if (confirmed !== this.confirmedText) {
            this.confirmedText = confirmed;
            this.callbacks.text(confirmed);
          }
        }
        this.dispatch();
      }
    };
    this.worker.onerror = (event) => this.callbacks.error(event.message || "Could not start captions");
    this.send({ type: "load", kind, language });
  }

  private send(request: CaptionRequest) {
    this.worker.postMessage(request, request.type === "audio" ? [request.samples.buffer] : []);
  }

  push(samples: Float32Array, channels: number, rate: number) {
    if (!this.ready || samples.length === 0) return;
    const max = Math.floor(captionBacklogSeconds * rate) * channels;
    const bounded = samples.subarray(Math.max(0, samples.length - max));
    const duration = bounded.length / channels / rate;
    if (bounded.length !== samples.length || this.queuedSeconds + duration > captionBacklogSeconds) {
      // Keep recent context while leaving room for audio that is still arriving.
      const retain = Math.max(duration, captionBacklogSeconds / 2);
      while (this.queue.length > 0 && this.queuedSeconds + duration > retain) {
        const dropped = this.queue.shift()!;
        this.queuedSeconds = Math.max(0, this.queuedSeconds - dropped.samples.length / dropped.channels / dropped.rate);
      }
      this.reset = true;
    }
    this.queue.push({ samples: bounded.slice(), channels, rate });
    this.queuedSeconds += duration;
    this.dispatch();
  }

  private dispatch() {
    if (this.busy) return;
    const first = this.queue.shift();
    if (first) {
      const batch = [first.samples];
      let samples = first.samples.length;
      while (this.queue[0]?.channels === first.channels && this.queue[0]?.rate === first.rate) {
        const next = this.queue.shift()!;
        batch.push(next.samples);
        samples += next.samples.length;
      }
      const pcm = batch.length === 1 ? first.samples : new Float32Array(samples);
      if (batch.length > 1) {
        let offset = 0;
        for (const block of batch) {
          pcm.set(block, offset);
          offset += block.length;
        }
      }
      this.queuedSeconds = Math.max(0, this.queuedSeconds - samples / first.channels / first.rate);
      // Carry forward words confirmed by the in-flight batch before resetting
      // the worker's audio history for the gap.
      if (this.reset) this.textBeforeGap = this.confirmedText;
      this.busy = true;
      this.send({
        type: "audio",
        epoch: this.epoch,
        samples: pcm,
        channels: first.channels,
        rate: first.rate,
        reset: this.reset,
      });
      this.reset = false;
    } else if (this.finishing) {
      this.finishing = false;
      this.busy = true;
      this.send({ type: "finish", epoch: this.epoch });
    }
  }

  restart() {
    this.epoch++;
    this.reset = true;
    this.finishing = false;
    this.queue = [];
    this.queuedSeconds = 0;
    this.confirmedText = "";
    this.textBeforeGap = "";
    this.callbacks.text("");
  }

  finish() {
    if (!this.ready) return;
    this.finishing = true;
    this.dispatch();
  }

  close() {
    this.worker.onmessage = null;
    this.worker.onerror = null;
    this.worker.terminate();
    this.ready = false;
    this.queue = [];
  }
}
