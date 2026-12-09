import type { MainModule as ClientBindings } from "./generated/client-bindings.js";
import type { MainModule as MirrorBindings } from "./generated/mirror-bindings.js";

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
