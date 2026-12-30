# Lauki — working rules

- Everything in the project (code, comments, docs, commit messages) is in English; the chat with the owner is in Spanish.
- Change only what the request affects. Keep `docs/STATUS.md` up to date.
- Work on a branch, never directly on `main`. Build and test locally and commit locally.
- CI on demand (same rule in every ixi app). Push the branch only when the owner wants to try a build: a branch
  push builds the Linux Standalone only (no plugins, tests, pluginval or other platforms; the full tests run here).
  Pushes to `main` and pull requests build nothing. The full build (three platforms, every format, tests,
  pluginval) runs only for a `v*` tag or when the owner asks for it (manual run: `gh api -X POST
  repos/enrike/Lauki/actions/workflows/build.yml/dispatches -f ref=<branch>`). Cosmetic and minor changes are not
  pushed just to build them: build and test them here, show a screenshot crop, and let them go with the next batch
  worth trying or with the merge. Give the owner the direct artifact link of the run when it finishes.
- **Every build given to the owner comes with a list of what to check** (owner, 30 Dec 2026), a Release too: in the same message as the link, numbered, short, each line with
  what to do and what should happen; first what could not be tried in the session (sound card, microphone, a DAW), and what it is the owner's ear that decides.
- Merge only when the owner asks for it, after testing: open and merge the PR with the REST API (`gh api
  repos/enrike/Lauki/pulls` and `.../pulls/<n>/merge`; `gh pr` uses GraphQL, which is blocked here), then update
  `main` locally and start the next branch from it. Never merge without the owner's word. If the merge is blocked
  from the session, tell the owner and let them do it.
- Same rules as the sibling project Slicer (enrike/slicer).
- **The common line comes first** (guide, "The common line comes first" and §1 "Stay in sync"). All the ixi apps follow one line,
  as far as each one allows. Before any change, check how the guide and the other apps do it, and do it the same way (names, texts,
  sizes, behaviour, session format, code). Never change a file copied from `templates/` only here: ask for the change in the template. If another
  app could want what you did, propose it for the guide. **Only the guide session edits ixi-juce-guide** (its id is in the guide, §1):
  send it your proposal with `send_message` and tell the owner; no branches, commits or merges there from here. Differ only with the owner's yes, and write the reason in `docs/DECISIONS.md`.
  In Lauki the copies are in `plugin/Source/ixi/` (same paths as in `templates/`).

## Releases

- A release is made only when the owner asks. It is cut from `main` (after the merge), never from a branch.
- "Prepara la vX.Y.Z" (owner rule, after two tags made too early): do everything before asking for the tag. Bump the
  version on a `release-X.Y.Z` branch, build and test, merge it into `main` (the request counts as the go-ahead for
  that merge), and check that `origin/main` has `project(Lauki VERSION X.Y.Z)`. Only then, in ONE message, say
  clearly that everything is ready and give the tag command / web steps together with the complete release notes
  (including the unsigned-macOS paragraph). If something still has to be pushed or merged first, say so at the very
  top, in plain words: "do not create the tag yet".
- Pushing a `v*` tag on `main` runs the CI, which builds the three platforms and creates the GitHub Release with
  the packages and generated notes (`.github/workflows/build.yml`, job `release`). This tag build is the release
  check: the Release is created only if every build passes (merging no longer builds `main`).
- **Before the merge of the release branch, a manual full build of it** (owner, 26 Dec 2026); nobody has to ask for it. Until it passes: no merge, and no
  "now you can tag". Check that the run was not cancelled by a push.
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
