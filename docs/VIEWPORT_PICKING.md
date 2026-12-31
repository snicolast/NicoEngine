# GPU picking for the editor

Proposed behaviour when picking is enabled. Keep the colour and depth results intact.

**One owner per pixel.** Return the original slot in the image clicked, e.g.
`R32_UINT` with 0 for no hit and `slot + 1` otherwise. Slot 0 and piece 0 are
valid. Preserve slots through sorting and instancing. An actor without a stable
key owns its pixel. An opaque polygon without a slot blocks picking behind it.

**Match coverage.** Use that image's camera, interpolation, viewport and scissor.
Holes and discarded fragments preserve the previous owner.

- **Model 2.** Match `BoardPicture::object_at` with `record_objects` on. Respect
  window and polygon order, checker holes and transparent texels, even when a
  farther copy wins.
- **Model 3.** Respect priorities, depth tests, WithWorld, `never_drawn` and
  cutouts. Clearing depth alone leaves the owner intact. Follow the nearest
  translucent surface and actual blend order. The last eligible contributing
  draw wins. Keep F8's exclusions for particles and fades below 16/255 vertex
  alpha. Depth-only passes, lighting, shadows and post effects never claim a hit.
- Apply front 2D coverage last, including shifted HUD bands and letters. Covered
  samples return no hit. Holes and rear planes leave the 3D result. For MSAA,
  choose the sample nearest the pixel centre, breaking ties by sample index.
  Never blend, upscale with a filter or accumulate IDs across images.

**Read back asynchronously.** Map the click through the displayed rectangle and
internal resolution. Ignore UI clicks and bars. Keep the slot mapping, session,
world, image serial and request number until completion. A game frame can have
several poses. Drop stale replies after resize, reset, reuse or a newer request
including deselection.

Resolve with `model2::world::pick_piece` on that list or
`viewer::InstanceInspector::hit` on that base frame. Local hits expire with
their frame. Only a verified `nico::inspection::Key` can follow a surviving
record in the same session and world. Retained copies own no pixels. Saved
edits still use `Mod::Which`.
