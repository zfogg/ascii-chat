import { captureVisualizationAudio } from "@ascii-chat/shared/hooks";

/** Read a media element independently of its local speaker gain. */
export function attachMediaCaptions(
  element: HTMLMediaElement,
  samples: (pcm: Float32Array, channels: number, rate: number) => void,
  restart: () => void,
  finish: () => void,
  fail: (message: string) => void,
): (() => void) | undefined {
  const media = element as HTMLMediaElement & {
    captureStream?: () => MediaStream;
    mozCaptureStream?: () => MediaStream;
  };
  const capture = media.captureStream ?? media.mozCaptureStream;
  if (!capture) {
    fail("This browser cannot capture file audio for captions");
    return;
  }
  let stream: MediaStream;
  let context: AudioContext;
  try {
    stream = capture.call(media);
    context = new AudioContext({ sampleRate: 48000 });
  } catch (error) {
    fail(error instanceof Error ? error.message : String(error));
    return;
  }

  let disposed = false;
  let detach: (() => void) | undefined;
  function update() {
    detach?.();
    detach = undefined;
    if (stream.getAudioTracks().length === 0) return;
    const source = context.createMediaStreamSource(stream);
    const stop = captureVisualizationAudio(context, source, (pcm) => {
      if (!disposed && !media.seeking && !media.paused) samples(pcm, 1, context.sampleRate);
    });
    detach = () => {
      stop();
      source.disconnect();
    };
  }
  media.addEventListener("seeking", restart);
  media.addEventListener("ended", finish);
  media.addEventListener("pause", finish);
  stream.addEventListener("addtrack", update);
  stream.addEventListener("removetrack", update);
  update();
  void context.resume().catch((error: unknown) => {
    if (!disposed) fail(error instanceof Error ? error.message : String(error));
  });
  return () => {
    disposed = true;
    media.removeEventListener("seeking", restart);
    media.removeEventListener("ended", finish);
    media.removeEventListener("pause", finish);
    stream.removeEventListener("addtrack", update);
    stream.removeEventListener("removetrack", update);
    detach?.();
    stream.getTracks().forEach((track) => track.stop());
    void context.close().catch(() => undefined);
  };
}
