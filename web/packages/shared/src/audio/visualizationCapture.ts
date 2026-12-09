import workletUrl from "./visualization-worklet.js?url";

/** Prepare a continuous, ordered PCM tap and signal when it is connected. */
export function prepareVisualizationAudio(
  context: AudioContext,
  source: AudioNode,
  onSamples: (samples: Float32Array) => void,
) {
  let disposed = false;
  let node: AudioWorkletNode | null = null;
  const ready = context.audioWorklet
    .addModule(workletUrl)
    .then(() => {
      if (disposed) return;
      node = new AudioWorkletNode(context, "visualization-pcm");
      node.port.onmessage = (event: MessageEvent<Float32Array>) => {
        if (!disposed) onSamples(event.data);
      };
      source.connect(node);
      node.connect(context.destination);
    });
  const dispose = () => {
    disposed = true;
    if (node) {
      source.disconnect(node);
      node.port.onmessage = null;
      node.port.close();
      node.disconnect();
    }
  };
  return { ready, dispose };
}

/** Attach a continuous, ordered PCM tap to a 48 kHz audio graph. */
export function captureVisualizationAudio(
  context: AudioContext,
  source: AudioNode,
  onSamples: (samples: Float32Array) => void,
): () => void {
  const tap = prepareVisualizationAudio(context, source, onSamples);
  void tap.ready.catch((error: unknown) => {
    if (context.state !== "closed") console.error("Audio visualization capture failed", error);
  });
  return tap.dispose;
}
