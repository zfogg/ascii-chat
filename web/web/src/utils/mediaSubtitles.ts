import type { MediaProbe } from "./mediaBuffer";

export type MediaSubtitle = {
  stream: number;
  language: string;
  isDefault: boolean;
  forced: boolean;
  webvtt: string;
};

export interface SubtitleReceiver {
  locale: string;
  ready(tracks: MediaSubtitle[]): void;
}

const textCodecs = new Set(["ass", "mov_text", "srt", "ssa", "subrip", "text", "webvtt"]);

export function subtitleLanguage(language = "") {
  try {
    return new Intl.Locale(language).language;
  } catch {
    return "";
  }
}

function preferred<T extends Omit<MediaSubtitle, "webvtt">>(tracks: T[], language: string): T | undefined {
  const requested = subtitleLanguage(language);
  let best: T | undefined;
  let bestScore = 0;
  for (const track of tracks) {
    if (language !== "auto" && (!requested || requested !== track.language)) continue;
    const score = (track.forced ? 1 : 3) + Number(track.isDefault);
    if (score > bestScore) {
      best = track;
      bestScore = score;
    }
  }
  return best;
}

export function preferredSubtitle(tracks: MediaSubtitle[], language: string) {
  return preferred(tracks, language);
}

/** Read only the tracks the caption language control can select. */
export async function extractMediaSubtitles(
  probe: MediaProbe,
  locale: string,
  read: (stream: number) => string | undefined | Promise<string | undefined>,
): Promise<MediaSubtitle[]> {
  const candidates = [];
  for (const stream of probe.streams ?? []) {
    if (stream.codec_type !== "subtitle" || stream.index === undefined || !textCodecs.has(stream.codec_name ?? "")) {
      continue;
    }
    candidates.push({
      stream: stream.index,
      language: subtitleLanguage(stream.tags?.language),
      isDefault: stream.disposition?.default === 1,
      forced: stream.disposition?.forced === 1,
    });
  }

  const chosen = new Set([preferred(candidates, "auto"), preferred(candidates, locale)]);
  const output: MediaSubtitle[] = [];
  for (const track of chosen) {
    if (!track) continue;
    const webvtt = await read(track.stream);
    if (webvtt?.startsWith("WEBVTT") && webvtt.includes("-->")) {
      output.push({ ...track, webvtt });
    }
  }
  return output;
}

export function subtitleCommand(stream: number) {
  return ["-nostdin", "-y", "-i", "input", "-map", "0:" + stream, "-c:s", "webvtt", "subtitles.vtt"];
}
