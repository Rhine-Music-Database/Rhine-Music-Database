"""Run the local transcription workflow from a mix, vocal clip or stem folder."""

import argparse
import json
import math
import tempfile
from pathlib import Path

import numpy as np
import soundfile as sf

from .audio import RATE, decode, load_stems, match_mix, separate
from .export import make_tracks, write_midis
from .pitch import download_reporter, pitch_stage
from .vocals import backing_version, guide_state, split_audio, trace_voices, vocal_state


def _save(path, x, pad=0):
    with sf.SoundFile(path, "w", samplerate=RATE, channels=x.shape[1], subtype="PCM_24") as f:
        if pad:
            f.write(np.zeros((round(pad * RATE), x.shape[1]), dtype="f"))
        f.write(x)


def run(args, work, *, report=lambda *_, **extra: None, render=None, select_lead=None):
    src = args.input
    report("读取音频与歌词", .05)
    if args.stems:
        stems = load_stems(src, args.start, args.duration)
        mix = sum(stems.values())
    else:
        mix = decode(src, args.start, args.duration)
        if args.vocals_only:
            stems = {"vocals": mix}
        else:
            include_strings = getattr(args, "strings", False)
            if include_strings:
                from . import strings_onnx

                strings_path = strings_onnx.model_path()
            report("分离乐器与人声", .12)
            model = getattr(args, "model", "demucs")
            span = .19 if include_strings else .32
            stems = separate(mix, args.device, lambda f: report("分离乐器与人声", .12 + span * f),
                             model=model, on_download=download_reporter(report, "分离乐器与人声", .12))
            if include_strings:
                report("从其他伴奏中分离弓弦乐组", .31)
                strings = strings_onnx.extract(
                    mix, stems["other"], args.device, strings_path,
                    lambda f: report("从其他伴奏中分离弓弦乐组", .31 + .13 * f))
                stems["other"] -= strings
                stems["strings"] = strings
    duration = len(mix) / RATE
    v = stems.get("vocals")
    level = mix.std()
    others = {k: x for k, x in stems.items() if k != "vocals" and x.std() > max(1.e-6, level * .006)}
    if args.bpm:
        bpm, beat0 = args.bpm, 0.0
        origin = "manual"
    elif not others:
        bpm, beat0 = 120.0, 0.0
        origin = "fallback"
    else:
        from .instruments import estimate_tempo

        guide = others.get("drums", mix)
        if guide.std() < 0.035 * level:
            guide = mix
        bpm, beat0 = estimate_tempo(guide, RATE)
        origin = "estimated"
    if not math.isfinite(bpm) or not 10 <= bpm <= 400:
        raise ValueError("Choose a tempo between 10 and 400 BPM")
    if args.beat is not None:
        beat0 = args.beat
    beat0 = float(beat0) % (60 / bpm)
    pad = (-beat0) % (60 / bpm)
    if pad < 0.001 or pad > (60 / bpm) - 0.001:
        pad = 0.0
    voices, primary = [], []
    isolated = args.vocals_only or args.stems
    with pitch_stage(report, "分析多声部和声", .45):
        if v is not None and v.std() > max(1.0e-6, level * 0.008):
            voices = trace_voices(v, RATE, args.voices, args.sensitivity, primary=primary)
    acoustic = vocal_state(mix, v, voices, RATE, isolated=isolated)
    state = guide_state(acoustic, mix, v, voices, RATE,
                        backing=not isolated and backing_version(args.title))
    # Only the rehearsal mix follows a changing melody. Keep source registers
    # untouched for the standalone transcription and isolated stem workflows.
    lead_index = None
    if select_lead and not isolated and state == "vocals" and voices:
        from .melody import arrange_lead

        voices, lead_index = arrange_lead(voices, select_lead(voices), primary=primary)
        # Alternating solos may now occupy just one track. Do not write an
        # empty WAV or offer a silent harmony in the track picker.
        lead_index = sum(bool(events) for events in voices[:lead_index])
        voices = [events for events in voices if events]
    parts = {}
    with pitch_stage(report, "转写乐器与旋律", .60):
        if others:
            from .instruments import transcribe_parts

            parts = transcribe_parts(others, RATE, bpm, beat0, mix=None if isolated else mix)
    tracks = make_tracks(voices, parts, duration, lead_index=lead_index or 0)
    if not tracks and not render:
        raise ValueError("No pitched or percussive notes passed the thresholds.")
    from .chords import estimate_chords

    report("估计小节与和弦", .72)
    chords = estimate_chords(parts, bpm, beat0, duration, stems=others, sr=RATE)
    write_midis(work, tracks, bpm, duration, pad, chords=chords)
    report("生成分轨与 MIDI 试听", .76)
    if not args.midi_only:
        if not isolated and "other" in stems:
            # Apply the same residual correction as the base model. Otherwise
            # adding a seventh lane would also change vocals, drums and keys.
            candidate = stems.pop("strings", None)
            if candidate is not None:
                stems["other"] += candidate
            match_mix(mix, stems)
            if candidate is not None:
                stems["other"] -= candidate
                stems["strings"] = candidate
        wav = work / "audio"
        wav.mkdir()
        with tempfile.TemporaryDirectory(dir=work) as tmp:
            tmp = Path(tmp)
            shared_gain = min(
                1.0,
                0.96
                / max(
                    0.001,
                    float(np.max(abs(mix))),
                    max(float(np.max(abs(x))) for x in stems.values()),
                ),
            )
            if args.player:
                _save(tmp / "mix.wav", mix * shared_gain)

            def save_part(k, x):
                _save(wav / (k + ".wav"), x * shared_gain, pad)
                if args.player and any(row["id"] == k for row in tracks):
                    path = tmp / (k + ".wav")
                    _save(path, x * shared_gain)
                    for row in tracks:
                        if row["id"] == k:
                            row["audio"] = path

            for k, x in stems.items():
                if k != "vocals" or not voices:
                    save_part(k, x)
            if voices:
                for i, voice in enumerate(split_audio(v, RATE, voices, lead_index=lead_index or 0), 1):
                    save_part("voice_" + str(i), voice)
            if render:
                _save(work / "original.wav", mix * shared_gain)
                render(tracks, duration)
            if args.player:
                report("制作离线试听页", .92)
                from .player import write_player

                write_player(
                    work / "listen.html",
                    args.title or src.stem,
                    duration,
                    bpm,
                    beat0,
                    tracks,
                    tmp / "mix.wav",
                    chords=chords,
                )
    meta = dict(
        duration_s=duration,
        excerpt_start_s=args.start,
        bpm=float(bpm),
        tempo_source=origin,
        beat0_s=beat0,
        strings="strings" in stems,
        chords=chords,
        audio_lead_in_s=pad,
        voice_limit=args.voices,
        sensitivity=args.sensitivity,
        voices=len(voices),
        vocal_state=state,
        acoustic_state=acoustic,
        lead_id=f"voice_{lead_index+1}" if lead_index is not None else "",
        tracks={r["id"]: len(r["notes"]) for r in tracks},
    )
    (work / "summary.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    return meta


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", type=Path)
    p.add_argument("-o", "--output", type=Path, required=True, help="New output folder")
    group = p.add_mutually_exclusive_group()
    group.add_argument(
        "--stems", action="store_true", help="Read named WAV/FLAC stems from a directory"
    )
    group.add_argument(
        "--vocals-only", action="store_true", help="Input is an isolated vocal ensemble"
    )
    p.add_argument(
        "--voices",
        type=int,
        choices=range(1, 7),
        default=4,
        help="Upper bound, not a requested count",
    )
    p.add_argument("--sensitivity", type=float, default=0.5, help="Harmony sensitivity (0..1)")
    p.add_argument("--bpm", type=float)
    p.add_argument(
        "--beat", type=float, help="Known beat position in seconds relative to excerpt start"
    )
    p.add_argument("--device", choices=["auto", "cpu", "mps", "cuda", "dml"], default="auto")
    p.add_argument("--model", choices=["demucs", "roformer"], default="demucs")
    p.add_argument("--strings", action="store_true", help="Experimental bowed-strings split from other")
    p.add_argument("--start", type=float, default=0.0)
    p.add_argument("--duration", type=float)
    out = p.add_mutually_exclusive_group()
    out.add_argument("--midi-only", action="store_true", help="Skip WAVs")
    out.add_argument("--player", action="store_true", help="Also create the offline listening desk")
    p.add_argument("--title")
    args = p.parse_args(argv)
    if args.strings and (args.stems or args.vocals_only):
        p.error("--strings requires a full mix")
    if not 0 <= args.sensitivity <= 1 or any(
        n is not None and not math.isfinite(n)
        for n in (args.beat, args.bpm, args.start, args.duration)
    ):
        p.error("Invalid numeric argument")
    if args.bpm is not None and not 10 <= args.bpm <= 400:
        p.error("Expected --bpm between 10 and 400")
    dest = args.output.resolve()
    if dest.exists():
        p.error(f"Refusing to overwrite {dest}. Choose another output folder.")
    dest.parent.mkdir(parents=True, exist_ok=True)
    try:
        with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
            run_dir = Path(tmp) / "result"
            run_dir.mkdir()
            meta = run(args, run_dir)
            run_dir.rename(dest)
    except (ValueError, ImportError, OSError, RuntimeError) as exc:
        p.exit(1, f"polytrack: {exc}\n")
    print(json.dumps(meta, ensure_ascii=False))
