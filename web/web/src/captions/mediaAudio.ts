import { prepareVisualizationAudio } from "@ascii-chat/shared/hooks";

/** Read a media element independently of its local speaker gain. */
export function attachMediaCaptions(
  element: HTMLMediaElement,
  samples: (pcm: Float32Array, channels: number, rate: number) => void,
  restart: () => void,
  finish: () => void,
  fail: (message: string) => void,
) {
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
  const input = context.createGain();
  const tap = prepareVisualizationAudio(context, input, (pcm) => {
    if (!media.seeking && !media.paused) samples(pcm, 1, context.sampleRate);
  });
  let source: MediaStreamAudioSourceNode | undefined;
  function update() {
    source?.disconnect();
    source = undefined;
    if (stream.getAudioTracks().length === 0) return;
    source = context.createMediaStreamSource(stream);
    source.connect(input);
  }
  media.addEventListener("seeking", restart);
  media.addEventListener("ended", finish);
  media.addEventListener("pause", finish);
  stream.addEventListener("addtrack", update);
  stream.addEventListener("removetrack", update);
  update();
  const reportError = (error: unknown) => {
    if (!disposed) fail(error instanceof Error ? error.message : String(error));
  };
  void context.resume().catch(reportError);
  const ready = tap.ready.catch(reportError);
  const dispose = () => {
    disposed = true;
    media.removeEventListener("seeking", restart);
    media.removeEventListener("ended", finish);
    media.removeEventListener("pause", finish);
    stream.removeEventListener("addtrack", update);
    stream.removeEventListener("removetrack", update);
    tap.dispose();
    source?.disconnect();
    stream.getTracks().forEach((track) => track.stop());
    void context.close().catch(() => undefined);
  };
  return { ready, dispose };
}
