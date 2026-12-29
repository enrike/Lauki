# Lauki — decisions that differ from the guide

Differences from ixi-juce-guide, each with the owner's yes and its reason (guide §1, "Stay in sync").

- `new session` keeps the loaded samples and empties the pads (Slicer removes the samples). Owner decision: in Lauki the
  library is what the pads are made of, and building it again after every new session would be slow. Said in the
  tooltip with `SessionRow::setNewSessionTooltip`.
- Plugin states of v0.3.2 and earlier keep the Session menu in a `SESSIONS` child; `Model::convertOldSessions` turns it
  into the common properties (guide §5, "One session code"). Lauki code, not the template.
- The pad menu has no `copy sound to` / `copy all to` (guide §3 has them where the items can be told apart by name or
  number): a pad shows neither on the field, and there may be hundreds. Copying is the right-button drag, with Shift for
  all. Owner's yes to the plan of 26 Dec 2026.
- Gate, Loop and Reverse are one control of three lit buttons, and Lock one of two (PAN, PITCH), instead of OFF | ON rows: as in the Boss SP-303
  (owner's list of Dec 2026). To be proposed for the guide if they stay.
- Loop crossfade takes no time from the loop (guide §6, "A loop that must keep time"; owner's yes, 29 Dec 2026). The web version crosses before the loop
  point, so there each pass is 5 ms shorter: the same session with the crossfade on sounds a little different in each, and in Lauki v0.4.0 and before.
