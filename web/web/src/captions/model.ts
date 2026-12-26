const model = {
  url:
    "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/ggml-tiny-q5_1.bin",
  bytes: 32_152_673,
  sha256: "818710568da3ca15689e31a743197b520007872ff9576237bda97bd1b469c3d7",
};
const cacheName = "ascii-chat-caption-model-v1";

async function verifiedBytes(response: Response): Promise<ArrayBuffer> {
  if (!response.ok) throw new Error("Could not download the caption model");
  const data = await response.arrayBuffer();
  if (data.byteLength !== model.bytes) throw new Error("Invalid caption model size");
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", data));
  const hex = Array.from(digest, (byte) => byte.toString(16).padStart(2, "0")).join("");
  if (hex !== model.sha256) throw new Error("Caption model checksum mismatch");
  return data;
}

export async function loadCaptionWeights(signal: AbortSignal): Promise<ArrayBuffer> {
  const cache = await globalThis.caches?.open(cacheName).catch(() => undefined);
  if (cache) {
    const saved = await cache.match(model.url).catch(() => undefined);
    if (saved) {
      try {
        return await verifiedBytes(saved);
      } catch {
        await cache.delete(model.url).catch(() => false);
      }
    }
  }
  const response = await fetch(model.url, { signal, credentials: "omit" });
  const data = await verifiedBytes(response);
  signal.throwIfAborted();
  if (cache) {
    await cache.put(model.url, new Response(data)).catch(() => undefined);
  }
  return data;
}
