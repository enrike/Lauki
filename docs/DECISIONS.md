# Lauki — decisions that differ from the guide

Differences from ixi-juce-guide, each with the owner's yes and its reason (guide §1, "Stay in sync").

- `new session` keeps the loaded samples and empties the pads (Slicer removes the samples). Owner decision: in Lauki the
  library is what the pads are made of, and building it again after every new session would be slow. Said in the
  tooltip with `SessionRow::setNewSessionTooltip`.
- Plugin states of v0.3.2 and earlier keep the Session menu in a `SESSIONS` child; `Model::convertOldSessions` turns it
  into the common properties (guide §5, "One session code"). Lauki code, not the template.
