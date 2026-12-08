import { type ReactNode, useEffect, useId, useRef } from "react";

export interface SettingsModalProps {
  open: boolean;
  onClose: () => void;
  children: ReactNode;
  title?: string;
}

/** Native dialog for renderer controls. The caller owns the open state. */
export function SettingsModal({ open, onClose, children, title = "Render settings" }: SettingsModalProps) {
  const ref = useRef<HTMLDialogElement>(null);
  const titleId = useId();
  useEffect(() => {
    const dialog = ref.current;
    if (!dialog || dialog.open === open) return;
    if (open) dialog.showModal();
    else dialog.close();
  }, [open]);

  return (
    <dialog
      ref={ref}
      aria-labelledby={titleId}
      onCancel={(event) => {
        event.preventDefault();
        onClose();
      }}
      style={{
        width: "min(54rem, calc(100% - 2rem))",
        maxHeight: "calc(100dvh - 2rem)",
        margin: "auto",
        border: "1px solid currentColor",
        borderRadius: "0.75rem",
        background: "var(--color-terminal-bg, Canvas)",
        color: "var(--color-terminal-fg, CanvasText)",
        colorScheme: "light dark",
        padding: "1rem",
      }}
    >
      <header style={{ display: "flex", alignItems: "center", justifyContent: "space-between", gap: "1rem" }}>
        <h2 id={titleId}>{title}</h2>
        <button type="button" autoFocus onClick={onClose} style={{ padding: "0.3rem 0.6rem" }}>
          Close
        </button>
      </header>
      {open && children}
    </dialog>
  );
}
