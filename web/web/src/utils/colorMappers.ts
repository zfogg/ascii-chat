import {
  ColorFilter as WasmColorFilter,
  colorFilterValues,
  ColorMode as WasmColorMode,
  colorModeValues,
} from "@ascii-chat/shared/wasm";
import type { ColorFilter, ColorMode } from "../components";

/**
 * Map Settings ColorMode to WASM mirror module enum
 */
export function mapColorModeToWasm(mode: ColorMode): WasmColorMode {
  return colorModeValues[mode];
}

/**
 * Map Settings ColorFilter to WASM mirror module enum
 */
export function mapColorFilterToWasm(filter: ColorFilter): WasmColorFilter {
  return colorFilterValues[filter];
}
