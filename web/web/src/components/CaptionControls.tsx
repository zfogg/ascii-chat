import { useEffect, useId } from "react";
import { Tooltip } from "./Tooltip";

export interface CaptionSettingsProps {
  enabled: boolean;
  toggle: () => void;
  locale: string;
  language: string;
  setLanguage: (language: string) => void;
}

export function CaptionSettings({ enabled, toggle, locale, language, setLanguage }: CaptionSettingsProps) {
  const tooltipId = useId();
  return (
    <div className="flex-1 min-w-[200px] flex items-center gap-2">
      <Tooltip text="Use AI to automatically generate captions from the audio" id={tooltipId} showOnFocus>
        <button
          type="button"
          aria-describedby={tooltipId}
          aria-keyshortcuts="T"
          aria-pressed={enabled}
          onClick={toggle}
          className={`w-full px-4 py-2 border rounded text-sm font-medium transition-colors ${
            enabled
              ? "border-transparent bg-terminal-2 text-terminal-bg hover:bg-terminal-10"
              : "bg-terminal-bg text-terminal-fg border-terminal-8 hover:border-terminal-fg"
          }`}
        >
          Captions
        </button>
      </Tooltip>
      {locale !== "auto" && (
        <select
          aria-label="Caption language"
          className="rounded border border-terminal-8 bg-terminal-0 px-2 py-1 text-sm"
          value={language}
          disabled={enabled}
          onChange={(event) => setLanguage(event.target.value)}
        >
          <option value={locale}>Browser language ({locale})</option>
          <option value="auto">Detect language</option>
        </select>
      )}
    </div>
  );
}

interface CaptionControlsProps {
  enabled: boolean;
  status: string;
  text: string;
  toggle: () => void;
  available: boolean;
}

export function CaptionControls({
  enabled,
  status,
  text,
  toggle,
  available,
}: CaptionControlsProps) {
  useEffect(() => {
    if (!available) return;
    const handle = (event: KeyboardEvent) => {
      const target = event.target instanceof HTMLElement ? event.target : null;
      if (
        event.defaultPrevented || event.repeat || event.ctrlKey || event.altKey || event.metaKey
        || event.key.toLowerCase() !== "t"
        || target?.isContentEditable || target?.closest("input, textarea, select, [role=dialog]")
      ) return;
      event.preventDefault();
      toggle();
    };
    document.addEventListener("keydown", handle);
    return () => document.removeEventListener("keydown", handle);
  }, [available, toggle]);

  if (!enabled && !status) return null;
  return (
    <p role="status" dir="auto" className="min-w-0 break-words border-t border-terminal-8 px-4 py-2">
      {enabled && text ? text : status}
    </p>
  );
}
