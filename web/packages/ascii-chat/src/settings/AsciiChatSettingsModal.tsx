import { AsciiChatModal, AsciiChatModalHeader } from "@ascii-chat/shared/components/modal/AsciiChatModal";
import { type ReactNode, useContext } from "react";
import { AsciiChatContext } from "../context/AsciiChatContext.js";
import {
  AsciiChatSettingsModalOptions,
  type AsciiChatSettingsModalOptionsProps,
} from "./AsciiChatSettingsModalOptions.js";
import "./AsciiChatSettingsModal.css";

export type AsciiChatSettingsModalProps =
  & {
    open: boolean;
    onClose: () => void;
    theme?: "green" | "light" | "dark";
  }
  & (
    | { children: ReactNode }
    | (Omit<AsciiChatSettingsModalOptionsProps, "config" | "onChange"> & {
      children?: never;
      config?: AsciiChatSettingsModalOptionsProps["config"];
      onChange?: AsciiChatSettingsModalOptionsProps["onChange"];
    })
  );

export function AsciiChatSettingsModal({
  open,
  onClose,
  theme = "green",
  ...props
}: AsciiChatSettingsModalProps) {
  const context = useContext(AsciiChatContext);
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
  if ("children" in props) return wrap(props.children);
  const config = props.config ?? context?.options;
  if (!config) throw new Error("AsciiChatSettingsModal requires options or AsciiChatProvider");
  return (
    <AsciiChatSettingsModalOptions
      {...props}
      config={config}
      wrap={wrap}
      onChange={(next, patch) => {
        context?.setOptions(next);
        props.onChange?.(next, patch);
      }}
    />
  );
}
