"""Lists the onsets of sounds in a 16-bit PCM WAV (the port's -SaAudioWav= capture): moments where
the short-term level jumps well above the level just before. For counting menu clicks in a burst
of fast navigation (bug 329, tools/capture_menu_tabs.ps1 -Wav) and similar short, repeated sounds.

    python tools/wav_onsets.py <file.wav> [--from 10.5] [--to 14] [--rise 6] [--floor -50]

Prints one line per onset (time in seconds, level in dBFS) and the count.
"""
import argparse
import math
import struct
import sys
import wave


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("wav")
    parser.add_argument("--from", dest="start", type=float, default=0.0, help="seconds")
    parser.add_argument("--to", dest="end", type=float, default=1e9, help="seconds")
    parser.add_argument("--rise", type=float, default=6.0, help="dB above the previous 10 ms")
    parser.add_argument("--floor", type=float, default=-50.0, help="dBFS an onset must reach")
    parser.add_argument("--gap", type=float, default=0.015, help="seconds between two onsets at least")
    args = parser.parse_args()
    with wave.open(args.wav, "rb") as w:
        if w.getsampwidth() != 2:
            print("only 16-bit PCM", file=sys.stderr)
            return 1
        rate, channels = w.getframerate(), w.getnchannels()
        frames = w.readframes(w.getnframes())
    samples = struct.unpack(f"<{len(frames) // 2}h", frames)
    window = max(1, rate // 500)  # 2 ms
    levels = []
    for start in range(0, len(samples) // channels - window, window):
        chunk = samples[start * channels:(start + window) * channels]
        rms = math.sqrt(sum(v * v for v in chunk) / len(chunk)) / 32768.0
        levels.append(20.0 * math.log10(rms) if rms > 0 else -120.0)
    step = window / rate
    onsets = []
    for i in range(5, len(levels)):
        t = i * step
        if t < args.start or t > args.end:
            continue
        before = max(levels[i - 5:i])
        if levels[i] >= args.floor and levels[i] - before >= args.rise:
            if not onsets or t - onsets[-1][0] >= args.gap:
                onsets.append((t, levels[i]))
    for t, level in onsets:
        print(f"{t:8.3f} s  {level:6.1f} dBFS")
    print(f"{len(onsets)} onsets")
    return 0


if __name__ == "__main__":
    sys.exit(main())
