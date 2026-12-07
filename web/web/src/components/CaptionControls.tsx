import { useEffect } from "react";

interface CaptionControlsProps {
  enabled: boolean;
  status: string;
  text: string;
  toggle: () => void;
  available: boolean;
  locale: string;
  language: string;
  setLanguage: (language: string) => void;
}

export function CaptionControls({
  enabled,
  status,
  text,
  toggle,
  available,
  locale,
  language,
  setLanguage,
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

  return (
    <div className="flex flex-wrap items-center gap-x-4 gap-y-1 border-t border-terminal-8 px-4 py-2">
      <button
        type="button"
        className="rounded border border-terminal-8 px-3 py-1 disabled:opacity-50"
        aria-label="Live captions"
        aria-keyshortcuts="T"
        aria-pressed={enabled}
        disabled={!available}
        onClick={toggle}
      >
        Captions
      </button>
      {available && locale !== "auto" && (
        <select
          aria-label="Caption language"
          className="rounded border border-terminal-8 bg-terminal-0 px-2 py-1"
          value={language}
          disabled={enabled}
          onChange={(event) => setLanguage(event.target.value)}
        >
          <option value={locale}>Browser language ({locale})</option>
          <option value="auto">Detect language</option>
        </select>
      )}
      {(enabled || status) && (
        <p role="status" dir="auto" className="min-w-0 flex-1 break-words">
          {enabled && text ? text : status}
        </p>
      )}
    </div>
  );
}
