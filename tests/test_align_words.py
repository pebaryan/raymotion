"""The parts of tools/align_words.py that need no speech model: matching script words to
heard words, and snapping to a generated WAV. Standard library only."""
import math
import os
import struct
import sys
import tempfile
import wave

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import align_words  # noqa: E402
import snap_words  # noqa: E402

failures = 0


def check(cond, what):
    global failures
    if not cond:
        print("FAIL " + what, file=sys.stderr)
        failures += 1


def heard(*words):
    return [{"text": t, "start": a, "end": b} for t, a, b in words]


def matching():
    items, matched = align_words.align(
        "We built twenty one chips.".split(),
        heard(("we", 0.1, 0.3), ("built", 0.3, 0.7), ("21", 0.7, 1.3), ("chips", 1.3, 1.8)), 2.0)
    check(matched == 3, "three words match")
    check([w for w, _, _ in items] == "We built twenty one chips.".split(), "the text is the script's")
    check(0.7 <= items[2][1] < items[3][1] < 1.3, "unmatched words sit between their neighbours")
    check(items[4][1:] == [1.3, 1.8], "matched words keep the heard times")
    items, matched = align_words.align(["alpha", "beta"], [], 1.0)
    check(matched == 0 and 0 < items[0][1] < items[1][1] < 1.0, "nothing heard: spread over the clip")


def snapping():
    # 0.5 s silence, 0.5 s tone, 0.4 s silence, 0.5 s tone, 0.3 s silence.
    rate = 16000
    samples = []
    for seconds, loud in ((0.5, False), (0.5, True), (0.4, False), (0.5, True), (0.3, False)):
        samples += [int(8000 * math.sin(i * 0.3)) if loud else 0 for i in range(int(seconds * rate))]
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "a.wav")
        with wave.open(path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(struct.pack("<%dh" % len(samples), *samples))
        items = [["one", 0.0, 1.2], ["two", 1.2, 2.2]]
        snap_words.snap(items, snap_words.envelope(path))
    check(abs(items[0][1] - 0.5) <= 0.02, "the first word starts with the sound")
    check(abs(items[0][2] - 1.0) <= 0.02 and abs(items[1][1] - 1.4) <= 0.02, "the pause is opened")
    check(abs(items[1][2] - 1.9) <= 0.02, "the last word ends with the sound")


matching()
snapping()
print("align_words tests: %d failures" % failures)
sys.exit(1 if failures else 0)
