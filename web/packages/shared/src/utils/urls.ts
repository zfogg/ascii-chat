import { service } from "../service";

/**
 * Shared URL constants and utilities for ascii-chat web ecosystem
 *
 * Handles environment-aware URLs (localhost in dev, production domains in prod)
 * Used for cross-site links and API routing across:
 * - ascii-chat.com (port 5173 / main domain)
 * - discovery.ascii-chat.com (port 5174 / discovery subdomain)
 * - web.ascii-chat.com (port 3000 / web subdomain)
 * - API server (port 3001 / api.ascii-chat.com or main domain)
 * - Discovery service (local or HTTPS-backed WebSocket)
 */

declare global {
  interface ImportMetaEnv {
    DEV: boolean;
    NODE_ENV?: string;
  }

  interface ImportMeta {
    readonly env: ImportMetaEnv;
  }
}

const isDev = import.meta.env.DEV;
const baseUrl = isDev ? "http://localhost" : "https://ascii-chat.com";
const discoveryBaseUrl = isDev
  ? "http://localhost"
  : service.discoverySite;
const webBaseUrl = isDev ? "http://localhost" : "https://web.ascii-chat.com";
const mainPort = isDev ? 5173 : 443;
const discoveryPort = isDev ? 5174 : 443;
const webPort = isDev ? 3000 : 443;

/**
 * Site base URLs
 * In dev: localhost with ports
 * In prod: actual domains with port 443
 */
export const SITES = {
  MAIN: `${baseUrl}:${mainPort}`,
  DISCOVERY: `${discoveryBaseUrl}:${discoveryPort}`,
  WEB: `${webBaseUrl}:${webPort}`,
  CRYPTO_DOCS: `${baseUrl}:${mainPort}/docs/crypto`,
} as const;

/**
 * API base URL
 * In dev: localhost:3001 (Vite will proxy /api to this)
 * In prod: same domain (uses relative URLs)
 */
export const API_BASE = isDev ? "http://localhost:3001" : "";

/**
 * Canonical session-string API. Every website uses this endpoint. The www host
 * is used directly because the apex redirects there and redirects are not CORS
 * responses.
 */
export const SESSION_STRINGS_API_BASE = isDev
  ? "http://localhost:3001"
  : service.projectHomepage;

/**
 * API endpoints with full URLs (for cross-origin requests in dev)
 */
export const API = {
  /** Get session strings from discovery service */
  SESSION_STRINGS: `${API_BASE}/api/session-strings`,
  /** Search man3 documentation */
  MAN3_SEARCH: `${API_BASE}/api/man3/search`,
  /** Health check endpoint */
  HEALTH: `${API_BASE}/api/health`,
} as const;

/**
 * Relative API endpoints (use these within the same origin)
 */
export const API_RELATIVE = {
  SESSION_STRINGS: "/api/session-strings",
  MAN3_SEARCH: "/api/man3/search",
  HEALTH: "/api/health",
} as const;

/**
 * Discovery service WebSocket connection URL
 */
export const DISCOVERY_SERVICE_URL = isDev
  ? `ws://localhost:${service.acdsWebSocketPort}`
  : `wss://${service.discoveryHost}`;

export type SiteKey = keyof typeof SITES;
