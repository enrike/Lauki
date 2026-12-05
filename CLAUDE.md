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
