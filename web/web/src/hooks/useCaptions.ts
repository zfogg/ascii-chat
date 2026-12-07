import { getWasmAssetUrl } from "@ascii-chat/shared/wasm";
import { useCallback, useEffect, useRef, useState } from "react";
import { CaptionSession } from "../captions/CaptionSession";

const browserLanguage = globalThis.navigator?.language.toLowerCase().split("-")[0] ?? "";
const locale = /^[a-z]{2,3}$/.test(browserLanguage) ? browserLanguage : "auto";

export function useCaptions() {
  const current = useRef<CaptionSession | null>(null);
  const [language, setLanguage] = useState(locale);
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
  const toggle = useCallback(() => {
    if (current.current) {
      stop();
      setEnabled(false);
      setText("");
      setStatus("");
      return;
    }
    setEnabled(true);
    setStatus("Loading caption model");
    try {
      current.current = new CaptionSession(getWasmAssetUrl("caption-web.mjs"), language, {
        text: setText,
        ready: () => setStatus("Listening"),
        error: fail,
      });
    } catch (error) {
      fail(error instanceof Error ? error.message : "Could not start captions");
    }
  }, [stop, fail, language]);
  useEffect(() => stop, [stop]);

  const push = useCallback((samples: Float32Array, channels: number, rate: number) => {
    current.current?.push(samples, channels, rate);
  }, []);
  const restart = useCallback(() => current.current?.restart(), []);
  const finish = useCallback(() => current.current?.finish(), []);

  return { enabled, status, text, toggle, push, restart, finish, fail, locale, language, setLanguage };
}
