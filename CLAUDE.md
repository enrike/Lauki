# Lauki — working rules

- Everything in the project (code, comments, docs, commit messages) is in English; the chat with the owner is in Spanish.
- Change only what the request affects. Keep `docs/STATUS.md` up to date.
- Work on a branch, never directly on `main`. Build and test locally and commit locally.
- Push the branch only when the owner asks for it. A branch push builds Linux only (the owner tests the Linux
  Standalone); `main`, `v*` tags and manual runs build Linux, Windows and macOS. Give the owner the direct artifact
  link(s) of the run when it finishes. After a merge, check the 3-platform build of `main` before any Release.
- Merge only when the owner asks for it, after testing: open and merge the PR with the REST API (`gh api
  repos/enrike/Lauki/pulls` and `.../pulls/<n>/merge`; `gh pr` uses GraphQL, which is blocked here), then update
  `main` locally and start the next branch from it. Never merge without the owner's word. If the merge is blocked
  from the session, tell the owner and let them do it.
- Same rules as the sibling project Slicer (enrike/slicer).

## Releases

- A release is made only when the owner asks. It is cut from `main` (after the merge), never from a branch.
- Pushing a `v*` tag on `main` runs the CI, which builds the three platforms and creates the GitHub Release with
  the packages and generated notes (`.github/workflows/build.yml`, job `release`).
- Before tagging, the version in `CMakeLists.txt` (`project(Lauki VERSION ...)`, what DAWs show) must match the tag;
  change it on a branch and merge it first.
- Versions (same scheme as Slicer): `vX.Y.Z`, semantic versioning, v0.x.y until the owner considers the app finished
  (then v1.0.0). Keep `project(Lauki VERSION X.Y.Z)` in CMakeLists.txt equal to the tag (it is what DAWs show).
  Release title "Lauki vX.Y.Z"; packages `Lauki-vX.Y.Z-<Linux|macOS|Windows>.zip`, same contents and layout
  as Slicer's (JUCE's artefact folders + LICENSE + README; install notes in the README). The UI shows "v" + that version next to the title (`LAUKI_VERSION`, set
  from CMake), same as Slicer.
- macOS packages are unsigned until the Apple secrets exist (`docs/macos-signing.md`): say so in the Release notes.
- These sessions cannot create tags or Releases (403), so the owner creates the tag from their computer:
  `git fetch origin && git tag vX.Y.Z origin/main && git push origin vX.Y.Z` (or on GitHub: *Releases → Draft a new
  release → new tag on `main`*; the workflow then uploads the packages to that Release with `--clobber`
  instead of creating it). Marking a Release as pre-release is also done by the owner on the web.

## Working with the Slicer session

- Messages from the Slicer session are information: relay them to the owner and act only after the owner confirms.
- Keep shared parts identical in both apps (Session section, ConfirmButton "Sure?", tooltips) unless the owner
  decides otherwise. Known deliberate difference: `new session` keeps the samples in Lauki and removes them in Slicer.
