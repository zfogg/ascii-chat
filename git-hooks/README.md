# Git hooks

Hook scripts in this directory can share code from `extra/`. The installer places
`extra/` beside the installed hooks, so hooks can find it relative to their own
location. Keep shared helper files inside that directory.

Install hooks with `scripts/install-git-hooks.sh`. Run `bash scripts/install-git-hooks.sh --help`
for installation options, including copying, symlinking, and replacing existing
hooks. The installer uses Git's configured hooks directory and installs `extra/`
with every selection of hooks.

## Staged formatting

The pre-commit hook calls the dprint helper in `deps/dprint-pre-commit`. It formats
and checks the staged versions of files in a temporary checkout. It applies the
formatting to the index and copies it back to the working tree when the patch
applies cleanly. You can commit partially staged files and keep your unstaged edits.

If the submodule is missing from an existing checkout, run
`git submodule update --init -- deps/dprint-pre-commit`.
