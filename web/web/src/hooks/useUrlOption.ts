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
  const setOptions = context?.setOptions;
  const setConnection = context?.setConnection;
  const [urlValue, setUrlValue] = useUrlState(key, initial, fragment);
  const nativeValue = browserOnly ? context?.connection[option] : context?.options[option];
  const previous = useRef({ urlValue, nativeValue });
  useLayoutEffect(() => {
    if (!setOptions || !setConnection) return;
    if (urlValue !== previous.current.urlValue || nativeValue === undefined) {
      if (browserOnly) {
        setConnection((current) => current[option] === urlValue ? current : { ...current, [option]: urlValue });
      } else {
        setOptions((current) => current[option] === urlValue ? current : { ...current, [option]: urlValue });
      }
    } else if (
      nativeValue !== previous.current.nativeValue
      && typeof nativeValue === "string"
      && nativeValue !== urlValue
    ) {
      setUrlValue(nativeValue);
    }
    previous.current = { urlValue, nativeValue };
  }, [
    urlValue,
    nativeValue,
    option,
    browserOnly,
    setOptions,
    setConnection,
    setUrlValue,
  ]);
  const setValue = useCallback(
    (value: string) => {
      setUrlValue(value);
      if (browserOnly) {
        setConnection?.((current) => current[option] === value ? current : { ...current, [option]: value });
      } else {
        setOptions?.((current) => current[option] === value ? current : { ...current, [option]: value });
      }
    },
    [setUrlValue, setOptions, setConnection, browserOnly, option],
  );
  return [typeof nativeValue === "string" ? nativeValue : urlValue, setValue] as const;
}
