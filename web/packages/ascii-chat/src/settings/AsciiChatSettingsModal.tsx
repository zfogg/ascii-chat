import {
  AsciiChatModal,
  AsciiChatModalHeader,
} from "@ascii-chat/shared/components/modal/AsciiChatModal";
import type { ReactNode } from "react";
import {
  AsciiChatSettingsModalOptions,
  type AsciiChatSettingsModalOptionsProps,
} from "./AsciiChatSettingsModalOptions.js";
import "./AsciiChatSettingsModal.css";

export type AsciiChatSettingsModalProps = {
  open: boolean;
  onClose: () => void;
  theme?: "green" | "light" | "dark";
} & ({ children: ReactNode } | (AsciiChatSettingsModalOptionsProps & { children?: never }));

export function AsciiChatSettingsModal({
  open,
  onClose,
  theme = "green",
  ...props
}: AsciiChatSettingsModalProps) {
  const wrap = (content: ReactNode) => (
    <AsciiChatModal
      open={open}
      onClose={onClose}
      className={`settings-modal settings-theme-${theme}`}
    >
      <AsciiChatModalHeader
        title="Settings"
        description="Adjust how ascii-chat renders and sends video."
        onClose={onClose}
      />
      {content}
      <footer className="settings-footer">
        <span>Changes apply as you adjust them.</span>
        <button type="button" onClick={onClose}>
          Done
        </button>
      </footer>
    </AsciiChatModal>
  );
  return "children" in props ? (
    wrap(props.children)
  ) : (
    <AsciiChatSettingsModalOptions {...props} wrap={wrap} />
  );
}
