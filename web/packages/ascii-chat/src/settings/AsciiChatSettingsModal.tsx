import { AsciiChatModal, AsciiChatModalHeader } from "@ascii-chat/shared/components/modal/AsciiChatModal";
import type { ReactNode } from "react";
import {
  AsciiChatSettingsModalFields,
  type AsciiChatSettingsModalFieldsProps,
} from "./AsciiChatSettingsModalFields.js";
import "./AsciiChatSettingsModal.css";

export type AsciiChatSettingsModalProps = {
  open: boolean;
  onClose: () => void;
  theme?: "green" | "light" | "dark";
} & ({ children: ReactNode } | (AsciiChatSettingsModalFieldsProps & { children?: never }));

export function AsciiChatSettingsModal({ open, onClose, theme = "green", ...props }: AsciiChatSettingsModalProps) {
  return (
    <AsciiChatModal open={open} onClose={onClose} className={`settings-modal settings-theme-${theme}`}>
      <AsciiChatModalHeader
        title="Settings"
        description="Adjust how ascii-chat renders and sends video."
        onClose={onClose}
      />
      {"children" in props ? props.children : <AsciiChatSettingsModalFields {...props} />}
      <footer className="settings-footer">
        <span>Changes apply as you adjust them.</span>
        <button type="button" onClick={onClose}>Done</button>
      </footer>
    </AsciiChatModal>
  );
}
