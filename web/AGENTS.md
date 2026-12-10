# Websites

- **`www/` — ascii-chat.com:** Project homepage with installation instructions,
  a live ASCII mirror demo, usage guides, and searchable CLI, configuration, and
  C API manual pages (`/man1`, `/man5`, `/man3`).
- **`web/` — web.ascii-chat.com:** Browser client using the C engine compiled to
  WebAssembly. `/mirror` renders webcam, file, or URL media locally; `/client`
  connects to servers over WebSocket; `/discovery` creates or joins named sessions
  through ACDS and WebRTC.
- **`discovery/` — discovery.ascii-chat.com:** Discovery-service information site
  with signaling/STUN/TURN status checks, SSH/GPG public keys and fingerprints,
  connection examples, security guidance, and self-hosting instructions.

All three are React/TypeScript apps and share components and utilities through
`packages/shared/` (`@ascii-chat/shared`).

The `ascii-chat` npm package lives in `packages/ascii-chat/`. Import the
renderer and options from `ascii-chat` and `ascii-chat/options`, capture hooks
and codecs from `ascii-chat/video`, transports from `ascii-chat/network`,
key handling from `ascii-chat/crypto`, and WASM and worker helpers from
`ascii-chat/util`. Workspace builds enable the `ascii-chat-source`
export condition so apps can consume source without building the npm package first.

## ChatGPT Sites

- **`openai-sites/code-atlas/` — code-guide.ascii-chat.com:**
  Interactive source map and guided walkthroughs of native C, TypeScript, and
  shared C/WASM implementations. This static Python/JavaScript project is hosted
  with the Sites plugin, separately from the three Vercel apps. Its dependencies
  use the shared pnpm workspace. Keep future ChatGPT Sites projects under
  `openai-sites/`.
- Keep generators, guide definitions, dependency manifests/lockfiles, authored
  `dist/index.html`, `dist/app.js`, `dist/guides.js`, `dist/style.css`, and
  `.openai/hosting.json` in Git. Ignore generated source data, standalone HTML,
  QA screenshots, dependency caches, `cloudflare-dist/`, and `.sites-checkout/`.
  Do not ignore the entire `dist/` directory: it contains authored frontend code.
- Install workspace dependencies with `vp install --frozen-lockfile` and run
  `vp run build:web atlas` from the repository root.
  Packaging parses complete references, validates every guide checkpoint against
  current source, highlights code, and creates the standalone bundle. Compression
  verifies a lossless round trip for the hosting payload. These are the atlas's
  build/check commands; the React lint and test workflow below applies to
  the three React apps.
- Python and JavaScript source scanners resolve the repository root three levels
  above the atlas directory. Update both when relocating a Site.
- Use the Sites skill to publish the compressed output through its isolated
  checkout. Preserve the recorded project ID, public access, and custom domain.
  Do not publish this Site through a Vercel release branch or commit credentials.
- Atlas view state uses scalar URL query parameters: `inspector=closed`,
  `expanded=true`, `node`, `edgeSource`/`edgeTarget`/`edgeKind`, `file`/`trace`,
  `detailFile`/`symbol`, `zoom`/`x`/`y`, and inspector `scroll`. The hash retains
  the guide/chapter. Omit default values, preserve unrelated query parameters,
  and restore after source data and the selected layout are ready.
- After packaging, serve `cloudflare-dist/` locally and run
  `vp exec node test-browser-state.mjs http://127.0.0.1:4189` from the atlas
  directory. This browser regression checks refresh and copied URLs across
  desktop/mobile sizes, including closed inspectors and selected connections.

# Using Vite+, the Unified Toolchain for the Web

Use Vite+ (`vp`) for web development, builds, lint, type checks, and tests. Use dprint with the repository root `dprint.json` for formatting.

## Vite+ Workflow

`vp` is a global binary that handles the full development lifecycle. Run `vp help` to print a list of commands and `vp <command> --help` for information about a specific command.

### Cached production builds

- From the repository root, run `vp run build:web` for the three websites.
  Run `vp run build:web www discovery web shared asciiChatPackage atlas` or
  select the packages you need. `vp run build:web all` builds all six.
- From a package directory, run `vp run build`. From `web/`, run
  `vp run build:websites` for the three websites or `vp run build` for all six.
  Use these entry points for production builds in agents, CI, and hooks.
  The launcher prepares inputs and invokes the internal Turbo tasks.
- Discovery needs its public SSH and GPG keys. The browser client uses the
  existing WASM build settings, including `ASCII_CHAT_WASM_USE_PREBUILT=1` for
  an up-to-date checked-in bundle. The `asciiChatPackage` build reads the files
  produced by `renderer-web`, `client-web`, and `crypto-web` in `build/web` or
  `ASCII_CHAT_WASM_ARTIFACT_DIR`.
- Read the `Cached` line and the JSON summaries under `.turbo/runs/` after
  building. Linked worktrees share the main checkout's `.turbo/cache/`.
  Matching commits, inputs, runtime, and artifacts can reuse entries.
- Use `vp dev` for development and run tests and standalone checks with Vite+.

### Start

- create - Create a new project from a template
- migrate - Migrate an existing project to Vite+
- config - Configure hooks and agent integration
- staged - Run linters on staged files
- install (`i`) - Install dependencies
- env - Manage Node.js versions

### Develop

- dev - Run the development server
- check --no-fmt - Run lint and TypeScript type checks
- lint - Lint code
- test - Run tests

### Execute

- run - Run monorepo tasks
- exec - Execute a command from local `node_modules/.bin`
- dlx - Execute a package binary without installing it as a dependency
- cache - Manage the task cache

### Build

- build - Build for production
- pack - Build libraries
- preview - Preview production build

### Manage Dependencies

Vite+ automatically detects and wraps the underlying package manager such as pnpm, npm, or Yarn through the `packageManager` field in `package.json` or package manager-specific lockfiles.

- add - Add packages to dependencies
- remove (`rm`, `un`, `uninstall`) - Remove packages from dependencies
- update (`up`) - Update packages to latest versions
- dedupe - Deduplicate dependencies
- outdated - Check for outdated packages
- list (`ls`) - List installed packages
- why (`explain`) - Show why a package is installed
- info (`view`, `show`) - View package information from the registry
- link (`ln`) / unlink - Manage local package links
- pm - Forward a command to the package manager

### Maintain

- upgrade - Update `vp` itself to the latest version

These commands map to their corresponding tools. For example, `vp dev --port 3000` runs Vite's dev server and works the same as Vite. `vp test` runs JavaScript tests through the bundled Vitest. The version of all tools can be checked using `vp --version`. This is useful when researching documentation, features, and bugs.

## Common Pitfalls

- **Using the package manager directly:** Do not use pnpm, npm, or Yarn directly. Vite+ can handle all package manager operations.
- **Always use Vite commands to run tools:** Don't attempt to run `vp vitest` or `vp oxlint`. They do not exist. Use `vp test` and `vp lint` instead.
- **Running scripts:** Vite+ commands take precedence over `package.json` scripts. If there is a `test` script defined in `scripts` that conflicts with the built-in `vp test` command, run it using `vp run test`.
- **Use the bundled Vitest, Oxlint, and tsdown:** Run them through Vite+.
- **Use Vite+ wrappers for one-off binaries:** Use `vp dlx` instead of package-manager-specific `dlx`/`npx` commands.
- **Import JavaScript modules from `vite-plus`:** Instead of importing from `vite` or `vitest`, all modules should be imported from the project's `vite-plus` dependency. For example, `import { defineConfig } from 'vite-plus';` or `import { expect, test, vi } from 'vite-plus/test';`. You must not install `vitest` to import test utilities.
- **Type-Aware Linting:** There is no need to install `oxlint-tsgolint`, `vp lint --type-aware` works out of the box.

## Review Checklist for Agents

- [ ] Run `vp install` after pulling remote changes and before getting started.
- [ ] Run `dprint fmt web/` and `dprint check web/` from the repository root. The root `dprint.json` covers all three apps and shared web code.
- [ ] Run `vp check --no-fmt` and `vp test` to validate lint, types, and behavior.
