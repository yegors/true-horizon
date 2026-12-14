# Working on True Horizon

Run commands from the directory containing this file. Start with `git status --short` and [the guide](CONTRIBUTING.md). Work on a branch. Keep unrelated edits intact.

## Local data

- Treat ignored files as private. Use `git ls-files` for discovery. Never read, summarize, upload, move or delete someone’s local data unless they ask. Git ignores are not access controls.
- Keep secrets and recordings in `.private/`, experiments in `.scratch/` and disposable build output in `.build/`. Use a separate subfolder per task. Leave existing tool caches, signing settings and `PodLinkSecret.h` in place.
- Use simulated inputs. Never publish logs, routes, crash dumps, identifiers, keys or details from a private test. Review visible text and metadata in images and design files. Check [data sources](docs/reference/attributions.md) before adding assets.
- Stage named files only. Never force-add ignored paths. Inspect `git diff --cached --stat`, run `python tools/check_private.py --staged` and review the staged changes before committing. Do this locally before pushing. A later deletion cannot retract a public commit.

## Changes and checks

- Use plain language. Expand unfamiliar abbreviations on first use. Keep measured results, simulations and plans distinct. Preserve the experimental status and known failures.
- Edit generators before their output. Keep numbered requirements and tests together. Explain any changed expectation. Run `bash tests/run.sh` or `.\tests\run.ps1` and the [checks for changed components](docs/guides/testing.md). Report skipped checks.
- Run browser tests on Linux. On Windows, before any fresh Chromium profile, verify a fixed version or a single effective `--disable-features` list containing both `AutofillAiWalletPrivatePasses` and `AutofillAmbientAutofill` alongside existing entries. Skip an unverified launch.
- Building does not authorize flashing devices, signing, deploying or publishing.
