"""tools/vu1_fast.py: the pairs that can run (used_words) and the ways in of a small made-up VU1 program."""
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import vu1_fast  # noqa: E402

NOP_UPPER, NOP_LOWER, E_BIT = 0x000002FF, 0x8000033C, 1 << 30


def program(pairs):
    return b"".join(struct.pack("<II", lower, upper) for lower, upper in pairs)


def iaddiu(it, constant):
    return (0x08 << 25) | ((constant >> 11) & 0xF) << 21 | it << 16 | (constant & 0x7FF)


class Vu1Fast(unittest.TestCase):
    def setUp(self):
        pairs = [(NOP_LOWER, NOP_UPPER)] * 48
        pairs[0] = (iaddiu(15, 40), NOP_UPPER)        # VI15 = pair 40
        pairs[1] = ((0x24 << 25) | 15 << 11, NOP_UPPER)  # JR VI15, pair 2 is its delay slot
        pairs[41] = (NOP_LOWER, NOP_UPPER | E_BIT)     # the end, pair 42 runs too, 43 is the next way in
        pairs[43] = (NOP_LOWER, NOP_UPPER | E_BIT)
        pairs[45] = (NOP_LOWER, NOP_UPPER | E_BIT)
        pairs[47] = (NOP_LOWER, NOP_UPPER)
        self.writer = vu1_fast.Writer("test", 0, program(pairs))

    def test_used_words_follow_the_jump_register(self):
        # ... and stop being known where the last continuation leaves the program
        self.assertIsNone(self.writer.used_words())
        pairs = [(NOP_LOWER, NOP_UPPER)] * 48
        pairs[0] = (iaddiu(15, 40), NOP_UPPER)
        pairs[1] = ((0x24 << 25) | 15 << 11, NOP_UPPER)
        pairs[42] = ((0x20 << 25) | 0x7FD, NOP_UPPER)  # B pair 40
        used = vu1_fast.Writer("test", 0, program(pairs)).used_words()
        self.assertEqual([k for k in range(64) if used[0] >> k & 1], [0, 1, 2, 40, 41, 42, 43])

    def test_ways_in(self):
        self.writer.find_blocks()
        self.assertTrue({0, 40 * 8, 43 * 8} <= self.writer.entries)


if __name__ == "__main__":
    unittest.main()
