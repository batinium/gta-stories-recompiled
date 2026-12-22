// [sa] Keeps each game time stamp (ps2PushGameFrameStamp) with the picture it belongs to. The stamps wait for the flips in a row; a flip
// nobody stamped (a loading picture) while a frame was still on its way took the next frame's stamp, and from then on every picture carried
// the time of the frame after it: what the host draws over people and cars stood one frame ahead of them. (Not in ps2_present.h: the text
// of the headers below include/ is the game packs' interface.)
#pragma once

#include <cstdint>

// Game thread, right before ps2PushGameFrameStamp: so many finished frames still wait for their flip. The newest that many stamps stay.
// -1: the newest one, whatever waits (as before).
void ps2KeepFrameStamps(int waiting);

// Frames shown at VBlanks (the PS2's own pace, a cap of 30): a flip ends no frame there. Game thread, at the flip: the oldest waiting stamp is
// what the pictures from the next VBlank on show.
void ps2NoteVBlankFlip();
// GS stage thread, right before endFrame: that stamp. For gsHwShownStampNs alone; the interpolation and the motion vectors do not see it.
void gsHwSetVBlankStamp(int64_t stampNs);

// Frames so far (any thread): 0 ended by a flip with a stamp, 1 by a flip without one, 2 by a VBlank (the game took too long, or its pace is the VBlank)
uint64_t ps2FrameStampCount(int which);
