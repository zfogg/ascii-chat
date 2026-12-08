import { createWasmModule } from "../util/wasm.js";
import type { MainModule } from "../wasm/generated/mirror-bindings.js";
type FaceModule = Pick<MainModule, "FaceFollowBinding">;

const canvas = new OffscreenCanvas(320, 240);
const context = canvas.getContext("2d", { willReadFrequently: true })!;
let enabled = false;
let module: FaceModule | undefined;
let detector: InstanceType<FaceModule["FaceFollowBinding"]> | undefined;
let dimensions = "";
let lastFrame = 0;
const ready = (async () => {
  module = await createWasmModule<FaceModule>("mirror", { pthreadPoolSize: 0 });
  detector = new module.FaceFollowBinding();
  return module;
})();

// Detection and composition both run here; rendering never waits for inference.
setInterval(() => {
  if (!module || performance.now() - lastFrame > 2500) return;
  const now = performance.now() / 1000;
  const values = detector!.tick(now, enabled);
  self.postMessage({
    type: "state",
    tick: now,
    values: Array.from(values),
  });
}, 16);

self.onmessage = async (
  event: MessageEvent<{
    bitmap: ImageBitmap;
    enabled: boolean;
    reset: boolean;
  }>,
) => {
  const { bitmap, reset } = event.data;
  try {
    await ready;
    enabled = event.data.enabled;
    const key = `${bitmap.width}x${bitmap.height}`;
    if (reset || dimensions !== key) {
      dimensions = key;
      detector!.reset();
    }
    const scale = Math.min(320 / bitmap.width, 240 / bitmap.height);
    const width = Math.max(1, Math.floor(bitmap.width * scale));
    const height = Math.max(1, Math.floor(bitmap.height * scale));
    canvas.width = width;
    canvas.height = height;
    context.drawImage(bitmap, 0, 0, width, height);
    const pixels = context.getImageData(0, 0, width, height).data;
    lastFrame = performance.now();
    if (detector!.detect(pixels, width, height, lastFrame / 1000)) {
      throw new Error("Invalid face detection frame");
    }
    self.postMessage({ type: "done" });
  } catch (error) {
    self.postMessage({ type: "error", message: String(error) });
  } finally {
    bitmap.close();
  }
};
