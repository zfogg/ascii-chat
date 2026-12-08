import { getWasmAssetUrl } from "@ascii-chat/shared/wasm";
import { useCallback, useEffect, useRef, useState } from "react";
import { CaptionSession } from "../captions/CaptionSession";

const browserLanguage = globalThis.navigator?.language.toLowerCase().split("-")[0] ?? "";
const locale = /^[a-z]{2,3}$/.test(browserLanguage) ? browserLanguage : "auto";

export function useCaptions() {
  const current = useRef<CaptionSession | null>(null);
  const [language, setLanguage] = useState(locale);
  const authoredActive = useRef(false);
  const [authoredText, setAuthoredState] = useState<string | null>(null);
  const authored = authoredText !== null;
  const [enabled, setEnabled] = useState(false);
  const [status, setStatus] = useState("");
  const [text, setText] = useState("");

  const stop = useCallback(() => {
    current.current?.close();
    current.current = null;
  }, []);
  const fail = useCallback((message: string) => {
    stop();
    setEnabled(false);
    setText("");
    setStatus(message);
  }, [stop]);
  const setAuthoredText = useCallback((cue: string | null) => {
    const hasTrack = cue !== null;
    if (authoredActive.current !== hasTrack) {
      authoredActive.current = hasTrack;
      setText("");
      setStatus("");
    }
    setAuthoredState(cue);
  }, []);
  const toggle = useCallback(() => {
    setEnabled((value) => !value);
    setText("");
    setStatus("");
  }, []);
  useEffect(() => {
    if (!enabled || authored) return;
    let open = true;
    queueMicrotask(() => {
      if (!open) return;
      try {
        current.current = new CaptionSession(getWasmAssetUrl("caption-web.mjs"), language, {
          text: setText,
          ready: () => setStatus("Listening"),
          error: fail,
        });
      } catch (error) {
        fail(error instanceof Error ? error.message : "Could not start captions");
      }
    });
    return () => {
      open = false;
      stop();
    };
  }, [authored, enabled, language, fail, stop]);

  const push = useCallback((samples: Float32Array, channels: number, rate: number) => {
    current.current?.push(samples, channels, rate);
  }, []);
  const restart = useCallback(() => current.current?.restart(), []);
  const finish = useCallback(() => current.current?.finish(), []);

  return {
    enabled,
    status: enabled ? (authored ? "" : status || "Loading caption model") : status,
    text: authoredText ?? text,
    toggle,
    push,
    restart,
    finish,
    fail,
    locale,
    language,
    setLanguage,
    authored,
    setAuthoredText,
  };
}
