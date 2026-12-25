import { useCallback, useEffect, useRef, useState } from "react";
import { probeVideoCodecs } from "./capabilities.js";
import { openVideoSource, type VideoSource, type VideoSourceInput } from "./openVideoSource.js";

export function useVideoCodecs(width = 320, height = 240, fps = 30) {
  const key = `${width}:${height}:${fps}`;
  const [result, setResult] = useState<{ key: string; value: Awaited<ReturnType<typeof probeVideoCodecs>> }>();
  useEffect(() => {
    let active = true;
    void probeVideoCodecs(width, height, fps).then((value) => {
      if (active) setResult({ key, value });
    });
    return () => {
      active = false;
    };
  }, [key, width, height, fps]);
  return result?.key === key ? result.value : undefined;
}

/** Own a capture source for the component lifetime. Call start from a user gesture. */
export function useVideoSource() {
  const active = useRef<VideoSource | undefined>(undefined);
  const generation = useRef(0);
  const [source, setSource] = useState<VideoSource>();
  const [error, setError] = useState<unknown>();
  const close = useCallback(() => {
    generation.current++;
    active.current?.close();
    active.current = undefined;
  }, []);
  useEffect(() => close, [close]);
  const stop = useCallback(() => {
    close();
    setSource(undefined);
  }, [close]);
  const start = useCallback(async (input: VideoSourceInput) => {
    stop();
    setError(undefined);
    const next = generation.current;
    try {
      const opened = await openVideoSource(input);
      if (next !== generation.current) {
        opened.close();
        return;
      }
      active.current = opened;
      setSource(opened);
    } catch (failure) {
      if (next === generation.current) setError(failure);
    }
  }, [stop]);
  return { source, start, stop, error };
}
