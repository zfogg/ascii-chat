# Git hooks

Run `make setup` from the repository root. It initializes the two hook
submodules and installs the dprint and Raplace variants from
[zfogg/pre-commit](https://github.com/zfogg/pre-commit) into Git's active hooks
directory. Run `bash scripts/install-git-hooks.sh --help` for the standalone
installer. Use `--force` if you intend to replace a conflicting hook from another
installer. Running setup again with the same files leaves the installation
untouched. An existing link to this repository's pre-commit script also stays
in place and runs both variants.

dprint formats the staged versions of files, then updates the index with the
formatted versions. It copies formatting back to the working tree when the
patch applies cleanly, so partially staged files keep their unstaged edits.

Raplace renders from the Git index in a temporary directory and checks the
tracked snapshots listed in `.raplace/cmake.json`. It uses the pinned Raplace
submodule via Cargo and CMake. When you change a template, config value, or
imported file, run `make templates`, then stage the updated snapshots along with
the inputs. An unstaged edit cannot satisfy a snapshot check.
