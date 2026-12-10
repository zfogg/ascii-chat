import { AsciiChatContext } from "ascii-chat/react";
import { useCallback, useContext, useLayoutEffect, useRef } from "react";
import { useUrlState } from "./useUrlState";

/** Keep the existing URL representation and the shared native option in sync. */
export function useUrlOption(
  key: string,
  option: string,
  initial: string,
  fragment = false,
  browserOnly = false,
) {
  const context = useContext(AsciiChatContext);
  const [urlValue, setUrlValue] = useUrlState(key, initial, fragment);
  const nativeValue = browserOnly ? context?.connection[option] : context?.options[option];
  const previous = useRef({ urlValue, nativeValue });
  useLayoutEffect(() => {
    if (!context) return;
    if (urlValue !== previous.current.urlValue || nativeValue === undefined) {
      if (browserOnly)
        context.setConnection((current) =>
          current[option] === urlValue ? current : { ...current, [option]: urlValue },
        );
      else
        context.setOptions((current) =>
          current[option] === urlValue ? current : { ...current, [option]: urlValue },
        );
    } else if (
      nativeValue !== previous.current.nativeValue &&
      typeof nativeValue === "string" &&
      nativeValue !== urlValue
    ) {
      setUrlValue(nativeValue);
    }
    previous.current = { urlValue, nativeValue };
  }, [
    urlValue,
    nativeValue,
    option,
    browserOnly,
    context?.setOptions,
    context?.setConnection,
    setUrlValue,
  ]);
  const setValue = useCallback(
    (value: string) => {
      setUrlValue(value);
      if (browserOnly)
        context?.setConnection((current) =>
          current[option] === value ? current : { ...current, [option]: value },
        );
      else
        context?.setOptions((current) =>
          current[option] === value ? current : { ...current, [option]: value },
        );
    },
    [setUrlValue, context?.setOptions, context?.setConnection, browserOnly, option],
  );
  return [typeof nativeValue === "string" ? nativeValue : urlValue, setValue] as const;
}
