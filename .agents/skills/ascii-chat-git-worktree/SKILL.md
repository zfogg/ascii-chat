---
name: ascii-chat-git-worktree
description: Create or use ascii-chat Git worktrees and configure CLI, WASM, or iOS builds with the main checkout's prebuilt dependency cache. Use whenever an ascii-chat task uses a Git worktree.
---

# ascii-chat Git worktrees

1. Run `git worktree list --porcelain` and `git status --short --branch`. Identify the main checkout and preserve its local work.
2. Create the requested worktree and initialize dependencies with `git submodule update --init --recursive` in that checkout.
3. Configure a worktree-local build directory before building. Default to `cmake --preset default -B build -DASCIICHAT_DEPS_CACHE_ROOT=<main-worktree>/.deps-cache`. Use the correct preset and the existing platform, compiler, architecture, and configuration cache when they differ. A build directory stores the source checkout's CMake state. The dependency cache belongs to the main checkout.
4. On Windows, add `-DVCPKG_MANIFEST_INSTALL=OFF` for a worktree build that uses prebuilt vcpkg dependencies. Verify the selected `VCPKG_INSTALLED_DIR` and triplet are under the main cache. Check the actual headers and libraries expected by the preset. If cached vcpkg packages are missing or CMake tries to install replacements for unchanged packages, stop and ask the user to refresh the active main cache with Robocopy from their private backup. Wait for the refresh. Never look for, list, copy from, or modify the backup.
5. For Ninja, run `ninja -C build -n ascii-chat` or the corresponding target before the first build. Reuse the existing compiled dependencies. If the plan schedules dependency compilation, inspect the selected provider, cache directory, build type, compiler, and paths embedded in CMake or Ninja state before running a real build. A source archive, a populated include directory, and a vcpkg package download cache do not establish that compiled artifacts are usable. If a dependency actually changed, identify the change and populate that configuration's shared cache before the first application build. Keep cached binaries and the main build directory intact.

## Publishing work in progress

When you create a worktree for an issue or a user request, commit at the first meaningful milestone and push the branch to open a draft PR. Keep committing and pushing at subsequent milestones as you work until the PR is ready to mark ready for review.

## Other CMake targets

- **WASM** uses Emscripten and a build directory separate from the native CLI. Follow the WASM skill for the toolchain and narrow targets. Pass the main `.deps-cache` root to the native parent or a direct `src/web` configuration. Verify `WEB_DEPS_CACHE_DIR` and the host tools resolve under the intended shared cache. Keep WebAssembly and native compiled artifacts in their matching caches.
- **iOS** uses separate CMake directories for simulator and device architectures. On macOS with the correct Xcode SDK selected, configure first using `cmake -S . -B build-ios-sim -G Ninja -DBUILD_IOS_SIM=ON -DCMAKE_OSX_ARCHITECTURES=<arch> -DASCIICHAT_DEPS_CACHE_ROOT=<main-worktree>/.deps-cache`, or use `BUILD_IOS_DEVICE=ON` with an independent device directory. Verify the iOS dependency paths match the SDK variant and architecture. The Swift app target is `ascii-chat-ios-app` and CMake enables Swift directly. The Apple toolchain provides SDK discovery and simulator commands through `xcrun`, and the XCFramework script uses `xcodebuild -create-xcframework`. Use the iOS setup available in the worktree's revision. [iOS CMake prototype](https://github.com/zfogg/ascii-chat/pull/626)
- Apply the same cache rule to any CMake entry point for C, C++, Objective-C, Objective-C++, or Swift.
