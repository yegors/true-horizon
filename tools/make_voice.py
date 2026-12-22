"""Speaks every alert the panel can raise and writes firmware/panel/VoiceClips.h.

It uses Piper (pip install piper-tts), an offline neural voice, with the Joe voice
(en_US-joe-medium, trained only on CC0 recordings). Fetch the voice once:
    python -m piper.download_voices en_US-joe-medium --data-dir .build/voice-model
then, from the project folder:
    python tools/make_voice.py
Piper speaks at 22,050 Hz; the clips are resampled to 16 kHz here and then encoded by
voice_clips.py.

Piper does not say a phrase the same way twice, and every clip in the header has been listened
to. So a phrase whose words are unchanged keeps the clip the header has, and only a new or
reworded one is spoken afresh: listen to those before they fly (tools/voice_wav.py writes any
clip of the header as a .wav). --all speaks every one again.
"""
import argparse
import os
import subprocess
import sys
import wave

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RATE = 16000

# (alert, spoken, speed). The alert is exactly as the flight display shows it
# (PanelAlerts.h), so the firmware finds a phrase by the text on screen. Speed is
# relative to the voice's own pace: 1.25 means 25 % quicker.
PHRASES = [
    # Warnings: one short phrase, repeated by the panel while the warning lasts.
    ("PULL UP", "Pull up", 1.2),
    ("STALL", "Stall", 1.2),
    ("OVERSPEED", "Overspeed", 1.2),
    ("PITCH DOWN", "Pitch down", 1.2),
    ("PITCH UP", "Pitch up", 1.2),
    ("ROLL LEFT", "Roll left", 1.2),
    ("ROLL RIGHT", "Roll right", 1.2),
    ("UNUSUAL ATTITUDE", "Unusual attitude", 1.2),
    ("GROUND CONTACT", "Ground contact", 1.1),
    # PULL UP for the ground or an obstacle ahead, in the words of TSO-C151c Table 4-1: found by these
    # names, not by a banner (PanelAlerts::spoken). "Pull up" alone is the sink rate's.
    ("TERRAIN PULL UP", "Terrain, terrain. Pull up, pull up.", 1.2),
    ("OBSTACLE PULL UP", "Obstacle, obstacle. Pull up, pull up.", 1.2),
    # Cautions: said once, again every ten seconds while the caution lasts.
    ("TERRAIN", "Caution, terrain. Caution, terrain.", 1.2),
    ("OBSTACLE", "Caution, obstacle. Caution, obstacle.", 1.2),
    # The premature descent.
    ("TOO LOW", "Too low. Too low.", 1.1),
    ("SINK RATE", "Sink rate. Sink rate.", 1.1),
    ("DON'T SINK", "Don't sink. Don't sink.", 1.1),
    ("GLIDEPATH", "Below glidepath", 1.1),
    ("APPROACHING STALL", "Approaching stall", 1.1),
    ("AIRSPEED LOW", "Airspeed low", 1.1),
    ("PITCH HIGH", "Pitch high", 1.1),
    ("BANK ANGLE", "Bank angle. Bank angle.", 1.1),
    ("PITCH LOW", "Pitch low", 1.1),
    ("ALTITUDE", "Altitude", 1.1),
    ("CAUTION SPEED", "Caution speed", 1.1),
    ("GPS INTERFERENCE", "GPS interference", 1.1),
    ("GPS LOST", "GPS lost", 1.1),
    ("ALT DISAGREE", "Altitude disagree", 1.1),
    ("ATT DISAGREE", "Attitude disagree", 1.1),
    ("ATTITUDE FAIL", "Attitude failed", 1.1),
    ("IAS DISAGREE", "Airspeed disagree", 1.1),
    ("POD LOST", "Pod lost", 1.1),
    ("AIRSPEED FAIL", "Airspeed failed", 1.1),
    ("POD BATTERY", "Pod battery low", 1.1),
    ("TERRAIN FAIL", "Terrain system failed", 1.1),
    ("TERRAIN N/A", "Terrain not available", 1.0),
    # Height calls come about a second apart near the ground, so they are quick.
    ("500 FT", "Five hundred", 1.2),
    ("400 FT", "Four hundred", 1.2),
    ("300 FT", "Three hundred", 1.2),
    ("200 FT", "Two hundred", 1.3),
    ("100 FT", "One hundred", 1.3),
    ("50 FT", "Fifty", 1.4),
    ("40 FT", "Forty", 1.4),
    ("30 FT", "Thirty", 1.4),
    ("20 FT", "Twenty", 1.4),
    ("10 FT", "Ten", 1.4),
    # Approach callouts (ApproachScreen.h): advisories, each said once on the way down.
    ("APPROACHING MINIMUMS", "Approaching minimums", 1.1),
    ("MINIMUMS", "Minimums", 1.1),
    ("MISSED APPROACH", "Missed approach", 1.1),
    # Terrain alerting is back after TERRAIN N/A: an advisory, said once.
    ("TERRAIN AVAILABLE", "Terrain available", 1.0),
    # GPS altitude and the altimeter part steadily, as a setting that is off does: an advisory, said once.
    # "Check altimeter" alone was heard as "Check out to meter" in two takes of six once encoded.
    ("CHECK ALTIMETER", "Check altimeter setting", 1.1),
    # The terrain alerting's test, asked for on the ground: its result, for the pilot to hear.
    ("TERRAIN TEST OK", "Terrain system test OK", 1.1),
    # The Settings test key.
    ("AUDIO CHECK", "Audio check", 1.1),
]


def resample(pcm, rate_in, rate_out):
    """Band-limited resampling by FFT; the clips start and end in silence, so the wrap is harmless."""
    if rate_in == rate_out:
        return pcm
    n_out = int(round(len(pcm) * rate_out / rate_in))
    spectrum = np.fft.rfft(pcm.astype(np.float64))
    keep = n_out // 2 + 1
    out = np.fft.irfft(spectrum[:keep], n_out) * (n_out / len(pcm))
    return np.clip(np.round(out), -32768, 32767).astype("<i2")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--voice", default=os.path.join(ROOT, ".build", "voice-model", "en_US-joe-medium.onnx"),
                        help="Piper voice model (.onnx, with its .onnx.json beside it)")
    parser.add_argument("--all", action="store_true", help="speak every phrase again, not only new wording")
    args = parser.parse_args()
    if not os.path.exists(args.voice):
        sys.exit(f"{args.voice} is missing. Fetch it with:\n"
                 "  python -m piper.download_voices en_US-joe-medium --data-dir .build/voice-model")
    from piper import PiperVoice, SynthesisConfig

    voice = PiperVoice.load(args.voice)
    work = os.path.join(ROOT, ".build", "voice")
    os.makedirs(work, exist_ok=True)
    for name in os.listdir(work):
        if name.endswith(".wav"):
            os.remove(os.path.join(work, name))
    header = os.path.join(ROOT, "firmware", "panel", "VoiceClips.h")
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from voice_clips import kept_clips

    kept = {} if args.all else kept_clips(header)
    manifest = []
    for i, (text, spoken, speed) in enumerate(PHRASES):
        if text in kept and kept[text][0] == spoken:
            manifest.append(f"{text}\t{spoken}\tkeep")
            continue
        config = SynthesisConfig(length_scale=1 / speed)
        pcm = np.concatenate([chunk.audio_int16_array for chunk in voice.synthesize(spoken, config)])
        pcm = resample(pcm, voice.config.sample_rate, RATE)
        path = os.path.join(work, f"{i:02d}.wav")
        with wave.open(path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes(pcm.tobytes())
        manifest.append(f"{text}\t{spoken}\t{path}")
    listing = os.path.join(work, "manifest.tsv")
    with open(listing, "w", encoding="utf-8") as f:
        f.write("\n".join(manifest) + "\n")
    subprocess.run([sys.executable, os.path.join(ROOT, "tools", "voice_clips.py"), listing, header], check=True)


if __name__ == "__main__":
    main()
