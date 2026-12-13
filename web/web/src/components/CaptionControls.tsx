import { AsciiChatModalSwitch } from "@ascii-chat/shared/components/modal/AsciiChatModal";
import { AsciiChatModalHelp } from "@ascii-chat/shared/components/modal/AsciiChatModalHelp";
import { useEffect } from "react";

export interface CaptionSettingsProps {
  enabled: boolean;
  toggle: () => void;
  locale: string;
  language: string;
  setLanguage: (language: string) => void;
}

export function CaptionSettings({ enabled, toggle, locale, language, setLanguage }: CaptionSettingsProps) {
  return (
    <section className="setting-section">
      <h3>Captions</h3>
      <div className="setting-row">
        <div className="setting-caption">
          <span>Captions</span>
          <AsciiChatModalHelp label="Captions" text="Use AI to automatically generate captions from the audio." />
        </div>
        <AsciiChatModalSwitch label="Captions" checked={enabled} onChange={toggle} keyShortcuts="T" />
      </div>
      {locale !== "auto" && (
        <div className="setting-row">
          <div className="setting-caption">
            <span>Caption language</span>
            <AsciiChatModalHelp
              label="Caption language"
              text="Choose the spoken language or detect it automatically."
            />
          </div>
          <select
            aria-label="Caption language"
            value={language}
            disabled={enabled}
            onChange={(event) => setLanguage(event.target.value)}
          >
            <option value={locale}>Browser language ({locale})</option>
            <option value="auto">Detect language</option>
          </select>
        </div>
      )}
    </section>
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
