import type { MainModule as ClientBindings } from "./generated/client-bindings";
import type { MainModule as MirrorBindings } from "./generated/mirror-bindings";

/** Bindings shared by the mirror and client raster worker modules. */
export interface TerminalRendererModule extends
  Pick<
    MirrorBindings,
    "AsciiRendererBinding" | "OptionsBinding"
  >
{
  MirrorSessionBinding?: MirrorBindings["MirrorSessionBinding"];
  ClientSessionBinding?: ClientBindings["ClientSessionBinding"];
}
