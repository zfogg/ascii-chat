import { type RefObject, useEffect } from "react";
import { type MediaSubtitle, preferredSubtitle, subtitleLanguage } from "../utils/mediaSubtitles";

export function useMediaTextTrack(
  videoRef: RefObject<HTMLVideoElement | null>,
  active: boolean,
  subtitles: MediaSubtitle[],
  language: string,
  update: (text: string | null) => void,
) {
  useEffect(() => {
    const elementVideo = videoRef.current;
    if (!elementVideo || !active) {
      update(null);
      return;
    }

    const video = elementVideo;
    let selected: TextTrack | undefined;
    let previousMode: TextTrackMode = "disabled";
    const clear = () => {
      if (selected) {
        selected.removeEventListener("cuechange", publish);
        selected.mode = previousMode;
        selected = undefined;
      }
    };
    function publish() {
      if (!selected) {
        update(null);
        return;
      }
      const lines = [];
      for (const cue of Array.from(selected.activeCues ?? [])) {
        if ("getCueAsHTML" in cue) {
          const text = (cue as VTTCue).getCueAsHTML().textContent?.trim();
          if (text) lines.push(text);
        }
      }
      update(video.ended ? "" : lines.join(" "));
    }
    const select = (track: TextTrack | undefined) => {
      if (selected !== track) {
        clear();
        if (track) {
          selected = track;
          previousMode = track.mode;
          track.mode = "hidden";
          track.addEventListener("cuechange", publish);
        }
      }
      publish();
    };
    const selectNative = () => {
      const tracks = Array.from(video.textTracks).filter(
        (track) => track !== element?.track && (track.kind === "captions" || track.kind === "subtitles"),
      );
      const wanted = subtitleLanguage(language);
      const matching = language === "auto" ? tracks : tracks.filter(
        (track) => wanted && wanted === subtitleLanguage(track.language),
      );
      select(matching.find((track) => track.mode === "showing") ?? matching[0]);
    };

    const authored = preferredSubtitle(subtitles, language);
    let element: HTMLTrackElement | undefined;
    let url: string | undefined;
    let allowNative = !authored;
    const refreshNative = () => {
      if (allowNative) selectNative();
    };
    video.textTracks.addEventListener("addtrack", refreshNative);
    video.textTracks.addEventListener("removetrack", refreshNative);
    video.addEventListener("seeked", publish);
    video.addEventListener("ended", publish);
    if (authored) {
      url = URL.createObjectURL(new Blob([authored.webvtt], { type: "text/vtt" }));
      element = document.createElement("track");
      element.kind = "subtitles";
      element.srclang = authored.language;
      element.src = url;
      element.addEventListener("error", () => {
        allowNative = true;
        selectNative();
      }, { once: true });
      video.append(element);
      select(element.track);
    } else {
      selectNative();
    }

    return () => {
      video.textTracks.removeEventListener("addtrack", refreshNative);
      video.textTracks.removeEventListener("removetrack", refreshNative);
      video.removeEventListener("seeked", publish);
      video.removeEventListener("ended", publish);
      clear();
      element?.remove();
      if (url) URL.revokeObjectURL(url);
    };
  }, [videoRef, active, subtitles, language, update]);
}
