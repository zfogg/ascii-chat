import { useId } from "react";
import { AsciiChatModalTooltip } from "./AsciiChatModalTooltip";

export function AsciiChatModalHelp({ label, text }: { label: string; text: string }) {
  const id = useId();
  return (
    <AsciiChatModalTooltip text={text} id={id} inline showOnFocus className="inline-flex shrink-0">
      <button
        type="button"
        aria-label={`${label} help`}
        aria-describedby={id}
        className="green-help"
      >
        <span aria-hidden="true">i</span>
      </button>
    </AsciiChatModalTooltip>
  );
}
