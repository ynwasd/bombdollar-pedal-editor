#!/usr/bin/env python3
"""Spoken effect names for the BombDollar Hothouse bundle.

SPDX-FileCopyrightText: 2026 Steve Barry / BombDollar
SPDX-License-Identifier: GPL-3.0-only

Two jobs:
  python3 make-voice-pack.py                 # make voice-pack.bin + a preview WAV (macOS only)
  python3 make-voice-pack.py --image IN OUT  # join the program and voice-pack.bin into one flash image

Clips: macOS Samantha voice, `say -r 190`, 22,050 Hz 16-bit mono, silence trimmed,
peak normalised to full scale (the pedal plays them at -18 dB, see voice.h).
The pack format is read by voice.h; keep the two in step.
"""
import argparse
import array
import os
import struct
import subprocess
import sys
import tempfile
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
RATE = 22050
MAGIC = 0x50564848  # "HHVP"
VERSION = 1
VOICE_PACK_OFFSET = 0x80000  # from the start of the program image; voice.h: kVoicePackQspiOffset - 0x40000
PROGRAM_LIMIT = 0x78000      # 480 KB: what the Daisy bootloader copies into SRAM
PLAY_GAIN = 0.125            # voice.h kGain: about -18 dB below full scale at the peak

# Order and names must match kSlots in slot-base.h. Slot 2 is reserved and gets silence.
NAMES = [
    "Signal Wreck", "Backscatter", "", "Drift Loom", "Bloom", "Afterimage",
    "Prism Wake", "Splice Relay", "Fault Garden", "Fracture Hall", "Cut Sequence",
    "Cold Archive", "Lanes", "Still Current", "Arcade Relay", "Dust Circuit",
    "Phantasmagoria", "Ghost Reel", "Longspan", "Needle Skip", "Shard", "Shatterbox",
    "Storybook", "Strings & Space", "Soft Recall", "Air Debris", "Rain Relay",
    "Glass Jaw", "Memory Drift", "Bit Fallout",
]

# What Samantha is asked to say, where the written name reads badly aloud.
SPOKEN = {
    "Strings & Space": "Strings and Space",
}


def speak(text):
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "clip.wav")
        subprocess.run(["say", "-v", "Samantha", "-r", "190", "--file-format=WAVE",
                        f"--data-format=LEI16@{RATE}", "-o", path, text], check=True)
        with wave.open(path, "rb") as w:
            assert w.getframerate() == RATE and w.getsampwidth() == 2 and w.getnchannels() == 1
            samples = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder != "little":
        samples.byteswap()
    return samples


def trim_and_normalise(samples):
    peak = max(abs(s) for s in samples) or 1
    gate = peak * 0.02
    start = next(i for i, s in enumerate(samples) if abs(s) > gate)
    end = len(samples) - next(i for i, s in enumerate(reversed(samples)) if abs(s) > gate)
    pad = int(RATE * 0.01)
    body = samples[max(0, start - pad):min(len(samples), end + pad)]
    scale = 32767.0 / max(abs(s) for s in body)
    out = array.array("h", (max(-32767, min(32767, round(s * scale))) for s in body))
    fade = min(len(out) // 4, int(RATE * 0.004))
    for i in range(fade):
        out[i] = round(out[i] * i / fade)
        out[-1 - i] = round(out[-1 - i] * i / fade)
    return out


def checksum(data):
    total = 0
    for b in data:
        total = (total * 31 + b) & 0xFFFFFFFF
    return total


def build_pack(clips):
    header_bytes = (6 + 2 * len(clips)) * 4
    table, data = [], bytearray()
    for clip in clips:
        table.append((header_bytes + len(data), len(clip)))
        data += clip.tobytes()
    pack = struct.pack("<6I", MAGIC, VERSION, RATE, len(clips), len(data), checksum(data))
    for offset, length in table:
        pack += struct.pack("<2I", offset, length)
    return pack + bytes(data)


def write_preview(clips, path):
    gap = array.array("h", [0] * int(RATE * 0.6))
    out = array.array("h", gap)
    for clip in clips:
        if len(clip) <= 64:
            continue  # reserved slot
        out += array.array("h", (round(s * PLAY_GAIN) for s in clip))
        out += gap
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(out.tobytes())


def make_clips(pack_path, preview_path):
    clips = []
    for name in NAMES:
        if not name:
            clips.append(array.array("h", [0] * 64))  # reserved slot: a few silent samples
            continue
        clip = trim_and_normalise(speak(SPOKEN.get(name, name)))
        clips.append(clip)
        print(f"{name:16s} {len(clip) / RATE:4.2f} s")
    pack = build_pack(clips)
    with open(pack_path, "wb") as f:
        f.write(pack)
    write_preview(clips, preview_path)
    print(f"{len(pack):,} bytes -> {pack_path}\npreview -> {preview_path}")


def make_image(program_path, pack_path, out_path):
    program = open(program_path, "rb").read()
    pack = open(pack_path, "rb").read()
    if len(program) > PROGRAM_LIMIT:
        sys.exit(f"program is {len(program):,} bytes; the bootloader only copies {PROGRAM_LIMIT:,}")
    if struct.unpack_from("<I", pack)[0] != MAGIC:
        sys.exit(f"{pack_path} is not a voice pack")
    image = program + b"\xff" * (VOICE_PACK_OFFSET - len(program)) + pack
    with open(out_path, "wb") as f:
        f.write(image)
    print(f"{out_path}: program {len(program):,} B + voice pack {len(pack):,} B at +0x{VOICE_PACK_OFFSET:X}"
          f" = {len(image):,} B")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--image", nargs=2, metavar=("PROGRAM_BIN", "OUT_BIN"))
    ap.add_argument("--pack", default=os.path.join(HERE, "voice-pack.bin"))
    ap.add_argument("--preview", default=os.path.join(HERE, "build", "bombdollar-effect-names-preview.wav"))
    args = ap.parse_args()
    if args.image:
        make_image(args.image[0], args.pack, args.image[1])
    else:
        os.makedirs(os.path.dirname(args.preview), exist_ok=True)
        make_clips(args.pack, args.preview)


if __name__ == "__main__":
    main()
