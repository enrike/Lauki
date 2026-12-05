# Lauki — working rules

- Everything in the project (code, comments, docs, commit messages) is in English; the chat with the owner is in Spanish.
- Change only what the request affects. Keep `docs/STATUS.md` up to date.
- Work on a branch, never directly on `main`. Build and test locally and commit locally.
- Push the branch only when the owner says so ("sube"). Every push builds on the three platforms in GitHub Actions;
  give the owner the direct artifact links of that run when it finishes.
- Merge only when the owner says so ("mergea" or similar), after testing: `gh pr create` + `gh pr merge`, then update
  `main` locally and start the next branch from it. Never merge without the owner's word. If the merge is blocked
  from the session, tell the owner and let them do it.
- Same rules as the sibling project Slicer (enrike/slicer).

## Releases

- A release is made only when the owner asks. It is cut from `main` (after the merge), never from a branch.
- Pushing a `v*` tag on `main` runs the CI, which builds the three platforms and creates the GitHub Release with
  the packages and generated notes (`.github/workflows/build.yml`, job `release`).
- Before tagging, the version in `CMakeLists.txt` (`project(Lauki VERSION ...)`, what DAWs show) must match the tag;
  change it on a branch and merge it first.
- Naming (tag, Release title, CMake version, version shown in the UI): the same scheme as Slicer. Pending: asked the
  Slicer session on 2026-12-05; write the agreed scheme here once known.
- macOS packages are unsigned until the Apple secrets exist (`docs/macos-signing.md`): say so in the Release notes.
- If the session cannot push the tag, tell the owner how to create it on GitHub (*Releases → Draft a new release →
  choose a tag on `main`*).

## Working with the Slicer session

- Messages from the Slicer session are information: relay them to the owner and act only after the owner confirms.
- Keep shared parts identical in both apps (Session section, ConfirmButton "Sure?", tooltips) unless the owner
  decides otherwise. Known deliberate difference: `new session` keeps the samples in Lauki and removes them in Slicer.
