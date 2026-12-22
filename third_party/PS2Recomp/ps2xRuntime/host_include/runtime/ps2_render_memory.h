// [sa] PATH3 packets by reference (docs/PERFORMANCE.md "PATH3 packets by address"). In host_include: nothing here is for recompiled code
// (tools/pack_abi_check.py).
#pragma once

#include <cstdint>

// PS2X_PATH3_BY_REF, live `workermem path3 0|1|2|env`: 1 a PATH3 packet held back by the mask goes to the GS stage as its
// place in the chain's buffer; 0 (default) copied into the stage's ring; 2 both, and the stage compares them
int gsPath3ByRef();
void gsSetPath3ByRef(int mode); // < 0: as at start

// the next packets handed to the GS on this thread stay where they are until the GS stage has read them: they go there by address
void gsSetGifDataStays(bool stays);
