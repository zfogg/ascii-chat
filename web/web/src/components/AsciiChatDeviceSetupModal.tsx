import { AsciiChatDeviceSetupModal as SharedAsciiChatDeviceSetupModal } from "@ascii-chat/shared/components/AsciiChatDeviceSetupModal";
import { useCallback, useRef } from "react";
import { cameraExposurePreference } from "../hooks/useCameraExposure";
import { useUrlState } from "../hooks/useUrlState";
import { useVideoEncodings } from "../hooks/useVideoEncodings";
import {
  getMediaDevicePreferences,
  getStoredMediaDevicePreferences,
  resolveCameraDeviceId,
  saveMediaDevicePreferences,
} from "../utils/mediaDevicePreferences";
function clearCameraIndex() {
  const url = new URL(window.location.href);
  url.searchParams.delete("videoDeviceIndex");
  window.history.replaceState(window.history.state, "", url);
}
export function AsciiChatDeviceSetupModal({
  open,
  onClose,
}: {
  open: boolean;
  onClose: () => void;
}) {
  const [preferences, setPreferences] = useUrlState(
    "mediaDevices",
    getStoredMediaDevicePreferences,
  );
  const committed = useRef(getMediaDevicePreferences());
  const cameraSearch = useRef(window.location.search);
  const readPreferences = useCallback(() => {
    committed.current = getMediaDevicePreferences();
    cameraSearch.current = window.location.search;
    return committed.current;
  }, []);
  const savePreferences = useCallback(
    (next: typeof preferences) => saveMediaDevicePreferences(next, committed.current),
    [],
  );
  const resolveCamera = useCallback(
    (options: Parameters<typeof resolveCameraDeviceId>[0]) =>
      resolveCameraDeviceId({ ...options, search: cameraSearch.current }),
    [],
  );
  const videoEncodings = useVideoEncodings();
  return (
    <SharedAsciiChatDeviceSetupModal
      open={open}
      onClose={onClose}
      preferences={preferences}
      onPreferencesChange={setPreferences}
      readPreferences={readPreferences}
      savePreferences={savePreferences}
      resolveCamera={resolveCamera}
      onCameraChange={clearCameraIndex}
      exposurePreference={cameraExposurePreference}
      videoEncodings={videoEncodings}
    />
  );
}
