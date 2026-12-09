import { Dialog, DialogBackdrop, DialogPanel, DialogTitle } from "@headlessui/react";
import type { ReactNode } from "react";
import "./Modal.css";

export { DialogTitle as ModalTitle } from "@headlessui/react";

interface ModalProps {
  open: boolean;
  onClose: () => void;
  children: ReactNode;
  className?: string;
  backdropClassName?: string;
  rootClassName?: string;
}

export function Modal({
  open,
  onClose,
  children,
  className = "",
  backdropClassName = "bg-black/75 backdrop-blur-sm",
  rootClassName = "",
}: ModalProps) {
  return (
    <Dialog open={open} onClose={onClose} className={`modal ${rootClassName}`}>
      <DialogBackdrop className={`modal-backdrop ${backdropClassName}`} />
      <div className="modal-viewport">
        <div className="modal-layout">
          <DialogPanel className={`modal-panel ${className}`}>
            {children}
          </DialogPanel>
        </div>
      </div>
    </Dialog>
  );
}

export function GreenModal({ className = "", backdropClassName = "", ...props }: ModalProps) {
  return (
    <Modal
      {...props}
      className={`green-modal ${className}`}
      backdropClassName={`green-modal-backdrop ${backdropClassName}`}
    />
  );
}

export function GreenModalHeader({
  title,
  description,
  onClose,
  closeLabel,
}: {
  title: string;
  description?: string;
  onClose: () => void;
  closeLabel?: string;
}) {
  return (
    <header className="green-modal-head">
      <div>
        <DialogTitle as="h2">{title}</DialogTitle>
        {description && <p>{description}</p>}
      </div>
      <button
        type="button"
        className="green-modal-close"
        aria-label={closeLabel ?? `Close ${title.toLowerCase()}`}
        onClick={onClose}
      >
        ×
      </button>
    </header>
  );
}

export function GreenSwitch({
  checked,
  onChange,
  disabled,
  label,
}: {
  checked: boolean;
  onChange: () => void;
  disabled?: boolean;
  label: string;
}) {
  return (
    <button
      type="button"
      className="green-switch"
      role="switch"
      aria-label={label}
      aria-checked={checked}
      disabled={disabled}
      onClick={onChange}
    />
  );
}
