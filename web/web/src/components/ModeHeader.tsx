import { GreenModal, GreenModalHeader } from "@ascii-chat/shared/components/Modal";
import { type ReactNode, useEffect, useId } from "react";
import { useUrlState } from "../hooks/useUrlState";
import { AnimatedPanel, PanelChevron } from "./AnimatedPanel";
import { DeviceSetupModal } from "./DeviceSetupModal";
import { PageControlBar, type PageControlBarProps } from "./PageControlBar";
import "./SettingsModal.css";

interface ModeHeaderProps {
  showSettings: boolean;
  settingsPanel?: ReactNode;
  connectionPanel?: ReactNode;
  controlBar: PageControlBarProps;
  onDeviceSetupOpenChange?: (open: boolean) => void;
}

/**
 * Shared page header shell for client, discovery, and mirror modes.
 *
 * Each connecting mode supplies its own connection form and details while the
 * shell keeps their spacing, settings panel, status row, and controls aligned.
 */
export function ModeHeader({
  showSettings,
  settingsPanel,
  connectionPanel,
  controlBar,
  onDeviceSetupOpenChange,
}: ModeHeaderProps) {
  const [deviceSetupOpen, setDeviceSetupOpen] = useUrlState("devices", false);
  const [networkOpen, setNetworkOpen] = useUrlState("network", true);
  const networkId = useId();
  useEffect(() => {
    onDeviceSetupOpenChange?.(deviceSetupOpen);
  }, [deviceSetupOpen, onDeviceSetupOpenChange]);
  const changeDeviceSetupOpen = (open: boolean) => {
    onDeviceSetupOpenChange?.(open);
    setDeviceSetupOpen(open);
  };

  return (
    <>
      <DeviceSetupModal
        open={deviceSetupOpen}
        onClose={() => changeDeviceSetupOpen(false)}
      />
      <GreenModal open={showSettings} onClose={() => controlBar.onSettingsClick?.()} className="settings-modal">
        <GreenModalHeader
          title="Settings"
          description="Adjust how ascii-chat renders and sends video."
          onClose={() => controlBar.onSettingsClick?.()}
        />
        {settingsPanel}
        <footer className="settings-footer">
          <span>Changes apply as you adjust them.</span>
          <button type="button" onClick={() => controlBar.onSettingsClick?.()}>Done</button>
        </footer>
      </GreenModal>
      {connectionPanel && (
        <section className="shrink-0 border-b border-terminal-8">
          <button
            type="button"
            aria-expanded={networkOpen}
            aria-controls={networkId}
            onClick={() => setNetworkOpen((open) => !open)}
            className="flex w-full items-center gap-2 px-4 py-3 text-sm cursor-pointer hover:bg-terminal-8/20"
          >
            <PanelChevron open={networkOpen} />
            Network settings
          </button>
          <AnimatedPanel open={networkOpen} id={networkId}>
            <div className="px-4 pt-1 pb-4">{connectionPanel}</div>
          </AnimatedPanel>
        </section>
      )}
      <div
        className={connectionPanel ? "px-4 py-4 border-b border-terminal-8" : undefined}
      >
        <PageControlBar
          {...controlBar}
          onDeviceSetupClick={() => changeDeviceSetupOpen(true)}
          compactVerticalSpacing={!!connectionPanel}
        />
      </div>
    </>
  );
}
