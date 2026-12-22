"""Word timings for a voice-over -> words.json, for captions, mouths and gestures.

    python tools/align_words.py assets/vo/<name>/lines.json

lines.json is a list (or {"lines": [...]}) of {"file": "line01.wav", "text": "..."}; the WAVs
sit beside it. Output: {"line01.wav": [[word, start, end], ...]}, one entry per script word,
seconds from the start of that WAV. sub::loadWords and rig::loadWords read it.

Whisper gives the timestamps; they are matched to the script's words (difflib on normalised
tokens), so the text is always the script's. Words the recogniser wrote differently (digits
for spoken numbers, merged hyphens) are placed between their matched neighbours by letter
count. Then tools/snap_words.py moves the clip edges and pauses onto the audio.

Needs torch, transformers, soundfile and scipy, and a Whisper model: --model or
WHISPER_MODEL (a local folder or a Hugging Face name).
"""
import argparse
import difflib
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snap_words  # noqa: E402


def norm(word):
    return "".join(ch for ch in word.lower() if ch.isalnum())


def align(script, heard, duration):
    """Times for the script's words from the recogniser's [{text, start, end}, ...].

    Returns ([[word, start, end], ...], number of words matched).
    """
    s_norm = [norm(w) for w in script]
    a_norm = [norm(w["text"]) for w in heard]
    times = [None] * len(script)
    matched = 0
    for block in difflib.SequenceMatcher(None, a_norm, s_norm, autojunk=False).get_matching_blocks():
        for k in range(block.size):
            a = heard[block.a + k]
            times[block.b + k] = (a["start"], a["end"])
            matched += 1
    i, n = 0, len(script)
    while i < n:
        if times[i] is not None:
            i += 1
            continue
        j = i
        while j < n and times[j] is None:
            j += 1
        t0 = times[i - 1][1] if i > 0 else (heard[0]["start"] if heard else 0.2)
        t1 = times[j][0] if j < n else (heard[-1]["end"] if heard else duration - 0.2)
        if t1 <= t0:
            t1 = t0 + 0.05 * (j - i)
        weights = [len(s_norm[k]) + 1 for k in range(i, j)]
        total, at = sum(weights), t0
        for k, weight in zip(range(i, j), weights):
            span = (t1 - t0) * weight / total
            times[k] = (at, at + span * 0.9)
            at += span
        i = j
    return [[w, round(a, 3), round(b, 3)] for w, (a, b) in zip(script, times)], matched


def recogniser(model, language):
    """A function from a WAV path to (heard words, duration)."""
    try:
        import soundfile
        import torch
        from scipy.signal import resample_poly
        from transformers import pipeline
    except ImportError as e:
        sys.exit(f"align_words: {e}. Run this with a Python that has torch, transformers, "
                 "soundfile and scipy.")
    cuda = torch.cuda.is_available()
    asr = pipeline("automatic-speech-recognition", model=model,
                   dtype=torch.float16 if cuda else torch.float32, device="cuda:0" if cuda else "cpu")

    def hear(path):
        audio, rate = soundfile.read(path, dtype="float32")
        if audio.ndim > 1:
            audio = audio.mean(axis=1)
        duration = len(audio) / rate
        if rate != 16000:  # Whisper wants 16 kHz; the pipeline does not resample raw arrays
            audio = resample_poly(audio, 16000, rate).astype("float32")
        out = asr({"raw": audio, "sampling_rate": 16000}, return_timestamps="word",
                  generate_kwargs={"language": language, "task": "transcribe"})
        words = []
        for chunk in out["chunks"]:
            text, (start, end) = chunk["text"].strip(), chunk["timestamp"]
            if text:
                words.append({"text": text, "start": start, "end": end if end is not None else start + 0.2})
        return words, duration

    return hear


def main():
    ap = argparse.ArgumentParser(description="Word timings for a voice-over (see the top of this file).")
    ap.add_argument("lines", help="lines.json; the WAVs sit beside it")
    ap.add_argument("--out", help="default: words.json beside lines.json")
    ap.add_argument("--model", default=os.environ.get("WHISPER_MODEL"), help="default: $WHISPER_MODEL")
    ap.add_argument("--language", default="english")
    ap.add_argument("--no-snap", action="store_true", help="keep the recogniser's edge times")
    args = ap.parse_args()
    if not args.model:
        ap.error("no model: pass --model or set WHISPER_MODEL")

    folder = os.path.dirname(os.path.abspath(args.lines))
    with open(args.lines, encoding="utf-8") as f:
        lines = json.load(f)
    lines = lines["lines"] if isinstance(lines, dict) else lines
    missing = [line["file"] for line in lines if not os.path.isfile(os.path.join(folder, line["file"]))]
    if missing:
        sys.exit("align_words: missing audio: " + ", ".join(missing))

    hear = recogniser(args.model, args.language)
    out = {}
    for line in lines:
        path = os.path.join(folder, line["file"])
        heard, duration = hear(path)
        script = line["text"].split()
        items, matched = align(script, heard, duration)
        if not args.no_snap:
            snap_words.snap(items, snap_words.envelope(path))
        out[line["file"]] = items
        print(f"{line['file']}: {matched}/{len(script)} words matched", flush=True)
    target = args.out or os.path.join(folder, "words.json")
    with open(target, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
    print("wrote " + target)


if __name__ == "__main__":
    main()
