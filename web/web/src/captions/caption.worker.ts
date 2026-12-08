import { CaptionAudio, captionBatch } from "./CaptionAudio";
import { loadCaptionWeights } from "./model";

type CaptionModule = {
  HEAPU8: Uint8Array;
  HEAPF32: Float32Array;
  UTF8ToString(ptr: number): string;
  stringToUTF8(value: string, ptr: number, max: number): void;
  _malloc(bytes: number): number;
  _free(ptr: number): void;
  _caption_begin(weights: number, length: number, language: number, threads: number): number;
  _caption_feed(pcm: number, count: number, catchUp: number): number;
  _caption_finish(): number;
  _caption_reset(): void;
  _caption_text(): number;
};

export type CaptionRequest =
  | { type: "load"; asset: string; language: string }
  | { type: "audio"; epoch: number; samples: Float32Array; channels: number; rate: number; reset: boolean }
  | { type: "finish"; epoch: number };

export type CaptionReply =
  | { type: "ready" }
  | { type: "processed"; epoch: number; text: string | undefined }
  | { type: "error"; message: string };

const worker = self as unknown as {
  postMessage(data: CaptionReply): void;
  onmessage: ((event: MessageEvent<CaptionRequest>) => void) | null;
};
const converter = new CaptionAudio();
let module: CaptionModule | undefined;
let pcmPointer = 0;
let revision: number | undefined;
let lastEpoch: number | undefined;
let loading = false;

async function load(asset: string, language: string) {
  if (!globalThis.crossOriginIsolated) throw new Error("This session cannot run threaded captions");
  const abort = new AbortController();
  const url = new URL(asset, self.location.href);
  const [loader, weights] = await Promise.all([
    import(/* @vite-ignore */ url.href) as Promise<{
      default(options: { locateFile(name: string): string }): Promise<CaptionModule>;
    }>,
    loadCaptionWeights(abort.signal),
  ]).catch((error: unknown) => {
    abort.abort();
    throw error;
  });
  const engine = await loader.default({ locateFile: (name) => new URL(name, url).href });
  // Allocate both staging blocks before taking a heap view, which can change on memory growth.
  const staged = engine._malloc(weights.byteLength);
  const lang = engine._malloc(32);
  try {
    if (!staged || !lang || !/^(auto|[a-z]{2,3})$/.test(language)) {
      throw new Error("Invalid caption model or language");
    }
    engine.HEAPU8.set(new Uint8Array(weights), staged);
    engine.stringToUTF8(language, lang, 32);
    const cores = navigator.hardwareConcurrency || 2;
    const threads = cores >= 6 ? 3 : Math.min(2, Math.max(1, cores - 1));
    if (engine._caption_begin(staged, weights.byteLength, lang, threads) !== 0) {
      throw new Error("Could not initialize the caption model");
    }
  } finally {
    engine._free(lang);
    engine._free(staged);
  }
  pcmPointer = engine._malloc(captionBatch * Float32Array.BYTES_PER_ELEMENT);
  if (!pcmPointer) throw new Error("Could not allocate the caption audio buffer");
  module = engine;
  worker.postMessage({ type: "ready" });
}

worker.onmessage = ({ data }) => {
  if (data.type === "load") {
    if (loading) return;
    loading = true;
    void load(data.asset, data.language).catch((error: unknown) => {
      worker.postMessage({ type: "error", message: error instanceof Error ? error.message : "Captions failed" });
    });
    return;
  }
  const engine = module;
  if (!engine) return;
  try {
    if (data.type === "audio" && (data.reset || lastEpoch !== data.epoch)) {
      engine._caption_reset();
      converter.reset();
      lastEpoch = data.epoch;
    }
    let used = 0;
    const copy = (pcm: Float32Array) => {
      engine.HEAPF32.set(pcm, pcmPointer / Float32Array.BYTES_PER_ELEMENT + used);
      used += pcm.length;
    };
    if (data.type === "audio") {
      converter.push(data.samples, data.channels, data.rate, copy);
    } else if (data.epoch === lastEpoch) {
      converter.finish(copy);
    }
    let updated = used ? engine._caption_feed(pcmPointer, used, 0) : revision;
    if (data.type === "finish" && data.epoch === lastEpoch) {
      updated = engine._caption_finish();
    }
    const text = updated !== revision ? engine.UTF8ToString(engine._caption_text()) : undefined;
    revision = updated;
    worker.postMessage({ type: "processed", epoch: data.epoch, text });
  } catch (error: unknown) {
    worker.postMessage({ type: "error", message: error instanceof Error ? error.message : "Captions failed" });
  }
};
