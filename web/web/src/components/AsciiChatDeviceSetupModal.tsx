import { AsciiChatDeviceSetupModal as SharedAsciiChatDeviceSetupModal } from "@ascii-chat/shared/components/AsciiChatDeviceSetupModal";
import { AsciiChatContext } from "ascii-chat/react";
import { type SetStateAction, useCallback, useContext, useLayoutEffect, useRef } from "react";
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
  if (url.href !== window.location.href) {
    window.history.replaceState(window.history.state, "", url);
  }
}
export function AsciiChatDeviceSetupModal({
  open,
  onClose,
}: {
  open: boolean;
  onClose: () => void;
}) {
  const context = useContext(AsciiChatContext);
  const [urlPreferences, setUrlPreferences] = useUrlState(
    "mediaDevices",
    getStoredMediaDevicePreferences,
  );
  const preferences = context?.devicePreferences ?? urlPreferences;
  const setDevicePreferences = context?.setDevicePreferences;
  const preferencesRef = useRef(preferences);
  useLayoutEffect(() => {
    preferencesRef.current = preferences;
  }, [preferences]);
  const setPreferences = useCallback(
    (action: SetStateAction<typeof preferences>) => {
      const next = typeof action === "function" ? action(preferencesRef.current) : action;
      preferencesRef.current = next;
      setUrlPreferences(next);
      setDevicePreferences?.(next);
    },
    [setDevicePreferences, setUrlPreferences],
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
