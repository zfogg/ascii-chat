import type { AsciiChatOptions } from "ascii-chat/options";

export type DemoSettings = AsciiChatOptions;

export interface DemoOption {
  id: string;
  label: string;
  description?: string;
  settings: DemoSettings;
  faceFollowDebug?: boolean;
}
