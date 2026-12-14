"""Writes the spoken alerts of firmware/panel/VoiceClips.h as .wav files, to listen to them.

A clip is what the panel plays: 8-bit G.711 mu-law at 16 kHz, decoded here to 16-bit. make_voice.py
speaks a new or reworded phrase afresh, and nothing but an ear can say it came out as words.
Usage: voice_wav.py <folder> [alert ...]      every clip, or only the alerts named ("TOO LOW")
"""
import os
import re
import sys
import wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from voice_clips import RATE, kept_clips  # noqa: E402


def linear(byte):
    """One G.711 mu-law byte as a 16-bit sample."""
    byte = ~byte & 0xFF
    magnitude = (((byte & 0x0F) << 3) + 0x84 << ((byte >> 4) & 7)) - 0x84
    return -magnitude if byte & 0x80 else magnitude


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    folder, wanted = sys.argv[1], sys.argv[2:]
    clips = kept_clips(os.path.join(ROOT, "firmware", "panel", "VoiceClips.h"))
    missing = [w for w in wanted if w not in clips]
    if missing:
        sys.exit(f"No clip for: {', '.join(missing)}")
    os.makedirs(folder, exist_ok=True)
    for alert, (spoken, data) in clips.items():
        if wanted and alert not in wanted:
            continue
        path = os.path.join(folder, re.sub(r"[^A-Za-z0-9]+", "-", alert).strip("-").lower() + ".wav")
        with wave.open(path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes(b"".join(linear(b).to_bytes(2, "little", signed=True) for b in data))
        print(f"{path}  {len(data) / RATE:.2f} s  \"{spoken}\"")


if __name__ == "__main__":
    main()
