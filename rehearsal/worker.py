"""One isolated, cancellable Polytrack analysis. stdout contains NDJSON only."""
from argparse import Namespace
from bisect import bisect_right
import contextlib
import hashlib
import json
import math
import os
from pathlib import Path
import sys
import tempfile
import uuid

if __name__ == "__main__":
    # Isolate the protocol before loading any Python or native dependencies.
    # redirect_stdout alone cannot intercept a native write to descriptor 1.
    _protocol = os.fdopen(os.dup(1), "w", encoding="utf-8", newline="\n")
    os.dup2(2, 1)

if __name__ == "__main__" and not __package__:
    # -I excludes the script directory. Load just the sibling package so
    # the player installation and the working directory stay off sys.path.
    from importlib.util import module_from_spec, spec_from_file_location
    spec = spec_from_file_location("rehearsal", Path(__file__).resolve().with_name("__init__.py"))
    sys.modules["rehearsal"] = package = module_from_spec(spec)
    spec.loader.exec_module(package)

from rehearsal.runtime import cache_dir

GROUPS = {"piano": ("piano_high", "piano_low"), "drums": ("kick", "snare", "hats", "cymbals")}
LABELS = {"piano": "钢琴", "drums": "鼓组", "vocals": "人声", "guitar": "吉他", "bass": "贝斯",
          "violin": "小提琴", "cello": "大提琴", "strings": "弓弦乐组 · 候选", "other": "其他伴奏"}
FORMAT = 1
ANALYSIS_REVISION = 6
MODELS = {"demucs": "HTDemucs", "roformer": "BS-RoFormer-SW"}
BACKENDS = {"cpu": "CPU", "dml": "DirectML", "cuda": "CUDA", "mps": "Core ML"}


def parameters(request):
    opts = request.get("options", {})
    mode = opts.get("mode", "mix")
    if mode not in ("mix", "vocals", "stems"):
        raise ValueError("未知音源类型")
    start, duration = float(opts.get("start", 0)), float(opts.get("duration", 0))
    voices, sensitivity = int(opts.get("voices", 4)), float(opts.get("sensitivity", .5))
    bpm, beat = float(opts.get("bpm", 0)), float(opts.get("beat", -1))
    device = opts.get("device", "auto")
    model = opts.get("model", "demucs") if mode == "mix" else ""
    strings = opts.get("strings", False)
    if not isinstance(strings, bool) or (strings and (not model or opts.get("purpose") in ("continuous", "band"))):
        raise ValueError("弓弦乐组仅支持单曲完整混音")
    if mode == "mix" and (not isinstance(model, str) or model not in MODELS):
        raise ValueError("未知分轨模型，请选择 HTDemucs 或 BS-RoFormer-SW")
    if (not all(math.isfinite(n) for n in (start, duration, bpm, beat)) or start < 0 or duration < 0
            or not 1 <= voices <= 6 or not 0 <= sensitivity <= 1 or (bpm and not 10 <= bpm <= 400)
            or device not in ("auto", *BACKENDS)):
        raise ValueError("请检查拆谱范围、速度、设备和声部参数")
    if model and device == "auto":
        from rehearsal.polytrack.demucs_onnx import automatic_device

        device = automatic_device()
    return Namespace(input=Path(request["path"]), title=request.get("title", ""), stems=mode == "stems",
                     vocals_only=mode == "vocals", player=False, cache=bool(opts.get("cache", True)), midi_only=False,
                     start=start, duration=duration or None, voices=voices, sensitivity=sensitivity,
                     model=model, device=device if model else "cpu", strings=strings,
                     bpm=bpm or None, beat=None if beat < 0 else beat)


def fingerprint(args, ranges=()):
    from rehearsal.polytrack.audio import IMPORT_PARTS
    from rehearsal.polytrack.pitch import MODEL_SHA, DEMUCS_SHA
    from rehearsal.polytrack.vocals import backing_version
    settings = {k: v for k, v in vars(args).items() if k not in ("input", "title")}
    # Preserve the previous cache key. HTML is now generated only on full export.
    settings["player"] = settings.pop("cache")
    separation_sha = None
    if not (args.stems or args.vocals_only):
        if args.model == "roformer":
            from rehearsal.polytrack.roformer_onnx import ROFORMER_SHA
            separation_sha = ROFORMER_SHA
        else:
            separation_sha = DEMUCS_SHA
        if args.device == "dml":
            from rehearsal.polytrack.demucs_onnx import dml_adapter
            settings["adapter"] = dml_adapter()
        if args.strings:
            from rehearsal.polytrack.strings_onnx import STRINGS_SHA
            settings["stringsSha"] = STRINGS_SHA
        # Timing and edition affect the actual melody assignment. Do not hash
        # translated text, artwork or other unrelated changes to metadata.
        settings.update(phrases=ranges, backing=backing_version(args.title))
    digest = hashlib.sha256(json.dumps([FORMAT, ANALYSIS_REVISION, MODEL_SHA, separation_sha, settings],
                                       sort_keys=True).encode())
    files = [args.input]
    if args.stems:
        files = [args.input / (part + ext) for part in IMPORT_PARTS for ext in (".wav", ".flac")
                 if (args.input / (part + ext)).is_file()]
    for path in files:
        if args.stems:
            digest.update(path.name.encode())
        digest.update(path.stat().st_size.to_bytes(8, "little"))
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1 << 20), b""):
                digest.update(block)
    return digest.hexdigest()


def lyric_ranges(lyrics, start_ms):
    """Return disjoint intervals in excerpt time, without storing any text."""
    if not isinstance(lyrics, dict):
        return ()
    try:
        doc = lyrics["document"]
        offset = start_ms + float(lyrics.get("offsetMs", 0)) + float(doc.get("offsetMs", 0))
        ranges = []
        for line in doc["lines"]:
            for part in line.get("words") or [line]:
                start = (float(part["startMs"]) - offset) / 1000
                end = (float(part.get("endMs", part["startMs"])) - offset) / 1000
                if math.isfinite(start) and math.isfinite(end) and end > start:
                    ranges.append((start, end))
    except (KeyError, ValueError, TypeError, AttributeError, OverflowError):
        return ()
    if not ranges:
        return ()
    starts, ends = [], []
    for start, end in sorted(ranges):
        if ends and start <= ends[-1]:
            ends[-1] = max(ends[-1], end)
        else:
            starts.append(start)
            ends.append(end)

    return starts, ends


def guide_index(voices, ranges, fallback=None):
    if fallback is None:
        fallback = max(range(len(voices)), key=lambda i: sum((b-a)*v for _, a, b, v in voices[i]))
    if not ranges or len(voices) < 2:
        return fallback
    starts, ends = ranges

    def overlap(notes):
        total = 0.
        for _, start, end, velocity in notes:
            i = bisect_right(ends, start)
            while i < len(starts) and starts[i] < end:
                total += velocity * (min(end, ends[i]) - max(start, starts[i]))
                i += 1
        return total

    scores = [overlap(notes) for notes in voices]
    return scores.index(max(scores)) if max(scores) > scores[fallback] else fallback


def guide_for_lyrics(session, lyrics):
    """For imported vocal lines the guide remains selectable after rendering."""
    fallback = session["leadId"]
    if not fallback or session.get("dynamicLead"):
        return fallback
    voices = {r["id"]: r["notes"] for r in session["tracks"] if r["id"].startswith("voice_") and r["notes"]}
    if fallback not in voices:
        return fallback
    ids = list(voices)
    ranges = lyric_ranges(lyrics, session["startMs"])
    return ids[guide_index(list(voices.values()), ranges, ids.index(fallback))]


def render_tracks(folder, tracks, duration):
    import numpy as np
    import soundfile as sf
    from rehearsal.polytrack.audio import RATE
    from rehearsal.polytrack.player import _level, _render

    rows = []
    files = {p.stem: p.relative_to(folder).as_posix() for p in (folder / "audio").glob("*.wav")}
    (folder / "preview").mkdir()
    transcribed = {r["id"]: r for r in tracks}
    # The recording is shared by the entire piano/drum group. A child is MIDI only.
    def add(key, parent=""):
        row = transcribed.get(key)
        entry = {"id": key, "label": LABELS.get(key, row["label"] if row else key),
                 "parentId": parent, "group": key in GROUPS, "audio": files.get(key, ""),
                 "midi": "", "notes": row["notes"] if row else []}
        if key.startswith("voice_"):
            entry["label"] = "人声 " + key[6:]
        if row:
            entry.update(ch=row["ch"], program=row["program"])
            signal = _render(row, RATE, round(duration * RATE))
            target = .045 if parent == "drums" else .085
            signal *= min(target / max(1e-6, _level(signal, RATE)), .95 / max(1e-6, np.max(abs(signal))))
            entry["midi"] = f"preview/{key}.wav"
            # RHINE duplicates mono samples on playback. Keep the original sample
            # clock and release tails without storing identical left/right data.
            sf.write(folder / entry["midi"], signal, RATE, subtype="PCM_16")
        rows.append(entry)

    for key in sorted(k for k in files if k.startswith("voice_")):
        add(key)
    for key in LABELS:
        if key in files:
            add(key)
            for child in GROUPS.get(key, ()):
                if child in transcribed:
                    add(child, key)
    return rows


def continuous_vocal_state(mix, vocals, rate):
    """Conservative evidence for the all-vocals mix, without requesting a pitch model."""
    import numpy as np

    # Measure local RMS against the mix, with a noise floor in quiet passages.
    # A single short leak from an instrument is not a sustained vocal phrase.
    width = max(1, rate // 4)
    starts = np.arange(0, len(mix), width)
    lengths = np.minimum(width, len(mix)-starts)

    def power(audio):
        return np.add.reduceat(np.einsum("ij,ij->i", audio, audio), starts)

    original = power(mix)
    voice = power(vocals)
    level = original.sum() / len(mix)
    if level <= 1.e-12:
        return "instrumental"
    relative = voice / np.maximum(original, level * .15**2 * lengths)
    strength = voice.sum() / original.sum()
    if ((strength < .01**2 and np.count_nonzero(relative >= .10**2) <= 1 and relative.max() < .15**2)
            or (strength < .05**2 and relative.max() < .10**2)):
        return "instrumental"
    if lengths[relative >= .25**2].sum() >= min(2 * rate, .5 * len(mix)):
        return "vocals"
    return "uncertain"


def _write_continuous(work, data, mix, stems, report):
    import soundfile as sf
    from rehearsal.polytrack.audio import RATE, match_mix

    vocals = stems["vocals"]
    state = continuous_vocal_state(mix, vocals, RATE)
    report("生成清唱与去鼓音频", .92)
    match_mix(mix, stems)
    mix -= stems["drums"]
    # The input buffer now holds the drumless mix. Preserve relative loudness,
    # attenuating both versions only where subtraction would cause PCM clipping.
    peak = max(1., float(mix.max()), float(-mix.min()), float(vocals.max()), float(-vocals.min()))
    data.update(vocals="vocals.wav", noDrums="noDrums.wav", vocalState=state, acousticState=state)
    for key, signal in (("vocals", vocals), ("noDrums", mix)):
        if peak > 1.:
            signal /= peak
        sf.write(work / data[key], signal, RATE, subtype="PCM_24")
    report("校验连续播放音频", .98)
    for key in ("vocals", "noDrums"):
        info = sf.info(work / data[key])
        if info.frames != len(mix) or info.samplerate != RATE or info.channels != 2:
            raise ValueError("连续播放音频与原曲未对齐")


def _staging_dir(root, staging):
    return (staging is not None and staging.parent == root and staging.name.startswith(".working-")
            and staging.resolve() == root.resolve() / staging.name and (staging / ".rhine-temporary").is_file())


@contextlib.contextmanager
def _workspace(root, staging):
    # Nest each attempt in the GUI's staging area so a kill can be cleaned
    # immediately, including during an accelerator retry.
    parent = staging if _staging_dir(root, staging) else root
    with tempfile.TemporaryDirectory(prefix=".working-", dir=parent) as tmp:
        (Path(tmp) / ".rhine-temporary").touch()
        work = Path(tmp) / "result"
        work.mkdir()
        yield work


def _publish_temporary(work, root, staging):
    destination = root / ("session-" + uuid.uuid4().hex)
    if _staging_dir(root, staging):
        # The GUI can still reclaim this session if the worker is killed
        # after rename but before its analysis.ready line reaches the pipe.
        with (staging / "published").open("x", encoding="utf-8") as marker:
            marker.write(destination.name)
    work.rename(destination)
    return destination


def background_mix(args, root, report, staging, purpose, backend, *, live_activity=False):
    """Separate once, without transcription. Only continuous playback needs recordings."""
    from rehearsal.polytrack.activity import ActivityProgress, stem_activity
    from rehearsal.polytrack.audio import RATE, decode, separate
    from rehearsal.polytrack.pitch import download_reporter

    report("读取歌曲", .03)
    mix = decode(args.input)
    report("分离乐器与人声", .06)
    tracker = ActivityProgress(mix) if purpose == "band" and live_activity else None

    def progress(fraction):
        extra = {"activity": tracker.activity} if tracker and tracker.activity is not None else {}
        report("分离乐器与人声", .06 + .82 * fraction, **extra)

    callbacks = {"on_stems": tracker.update} if tracker else {}
    if purpose == "continuous":
        callbacks["on_download"] = download_reporter(report, "分离乐器与人声", .06)
    stems = separate(mix, args.device, progress, model=args.model, **callbacks)
    report("检测声部演奏时段", .90)
    # Measure before residual projection mutates the original stems and input.
    activity = tracker.activity if tracker and tracker.processed == len(mix) else stem_activity(mix, stems)
    data = dict(version=FORMAT, purpose=purpose, cache=False, leadId="",
                model=args.model, **backend,
                startMs=0, durationMs=len(mix)*1000/RATE, leadInMs=0,
                activity=activity)
    with _workspace(root, staging) as work:
        (work / ".rhine-temporary").touch()
        if purpose == "continuous":
            _write_continuous(work, data, mix, stems, report)
        (work / "manifest.json").write_text(json.dumps(data, allow_nan=False), encoding="utf-8")
        destination = _publish_temporary(work, root, staging)
    return destination / "manifest.json"


def _cached_session(manifest, key=None):
    """Reject incomplete metadata and links escaping a session before using any audio."""
    try:
        folder = manifest.parent.resolve(strict=True)
        if (folder != cache_dir().resolve() / manifest.parent.name or manifest.parent.is_symlink()
                or manifest.name != "manifest.json" or manifest.is_symlink()
                or not manifest.is_file() or manifest.stat().st_size > 64 << 20):
            return None
        data = json.loads(manifest.read_text(encoding="utf-8"))
        if (data["version"] != FORMAT or data["cache"] is not True
                or (key is not None and data["fingerprint"] != key)
                or not isinstance(data["tracks"], list) or not 1 <= len(data["tracks"]) <= 64
                or not isinstance(data["leadId"], str) or data["original"] != "original.wav"
                or not all(math.isfinite(data[k]) and data[k] >= 0
                           for k in ("durationMs", "leadInMs", "startMs", "beat0Ms", "bpm"))
                or not data["durationMs"] or not data["bpm"]):
            return None

        def local(name):
            path = folder / name
            return path.is_file() and path.resolve(strict=True).is_relative_to(folder) and path.stat().st_size > 0

        if not local(data["original"]):
            return None
        parts = set()
        for row in data["tracks"]:
            part = row["id"]
            if (not part.isidentifier() or part in parts or not (row["audio"] or row["midi"])
                    or not isinstance(row["notes"], list)
                    or any(not isinstance(note, list) or len(note) != 4 or not all(map(math.isfinite, note))
                           for note in row["notes"])):
                return None
            parts.add(part)
            for field, directory in (("audio", "audio"), ("midi", "preview")):
                name = row[field]
                if name != "" and (name != f"{directory}/{part}.wav" or not local(name)):
                    return None
        if data["leadId"] and data["leadId"] not in parts:
            return None
        return data
    except (OSError, ValueError, KeyError, TypeError, AttributeError, RuntimeError, OverflowError):
        return None


def export_player(manifest, title):
    """Build the offline desk only for a full export of a persistent local session."""
    from rehearsal.polytrack.export import DRUMS
    from rehearsal.polytrack.player import write_player

    data = _cached_session(manifest)
    if data is None:
        raise ValueError("本地拆谱缓存无效，请重新拆谱")
    folder = manifest.parent
    rows = []
    for row in data["tracks"]:
        if not row["midi"]:
            continue
        # Older cached previews predate the HTML export metadata. Their
        # recorded MIDI sound needs only the percussion channel distinction.
        row.setdefault("ch", 9 if row["id"] in DRUMS else 0)
        row.setdefault("program", 0)
        audio = folder / row["audio"] if row["audio"] else None
        rows.append(dict(row, audio=audio, preview=folder / row["midi"], lead_in=data["leadInMs"] / 1000))
    write_player(folder / "listen.html", title, data["durationMs"] / 1000, data["bpm"],
                 data["beat0Ms"] / 1000, rows, folder / data["original"], chords=data.get("chords", []))


def _devices(request, device):
    """Rank DirectML hardware without changing its DXGI IDs or explicit device choices."""
    if device == "cpu" or request.get("options", {}).get("device", "auto") != "auto":
        return [(device, None)]
    if device != "dml" or "dmlAdapters" not in request:
        return [(device, None), ("cpu", None)]

    preferred = None
    if "RHINE_DML_ADAPTER" in os.environ or "DESKPET_DML_ADAPTER" in os.environ:
        from rehearsal.polytrack.demucs_onnx import dml_adapter

        preferred = int(dml_adapter())
    adapters = sorted(request["dmlAdapters"], key=lambda gpu: (gpu["index"] != preferred, gpu["integrated"]))
    return [("dml", gpu) for gpu in adapters] + [("cpu", None)]


def analyze(request, report, *, staging=None, live_activity=False):
    from rehearsal.polytrack.demucs_onnx import AcceleratorError, use_dml_adapter

    args = parameters(request)
    devices = _devices(request, args.device)
    for attempt, (device, gpu) in enumerate(devices):
        args.device = device
        backend = dict(backendLabel=BACKENDS[device])
        if gpu is not None:
            kind = "核显" if gpu["integrated"] else "独显"
            backend.update(backendLabel=f"DirectML · {kind}", adapterIndex=gpu["index"], adapterName=gpu["name"])
        if attempt:
            report(f"加速设备不可用，切换到 {backend['backendLabel']}", .01)
        # Unwind the failed model/session before retrying from the cache lookup.
        # Fingerprinting, separation and the optional strings pass share the adapter.
        selection = use_dml_adapter(gpu["index"]) if gpu is not None else contextlib.nullcontext()
        with selection:
            try:
                return _analyze(args, request, report, staging, live_activity, backend)
            except AcceleratorError:
                if attempt + 1 == len(devices):
                    raise


def _analyze(args, request, report, staging, live_activity, backend):
    if args.model:
        send = report
        prefix = f"{MODELS[args.model]} · {backend['backendLabel']} · "
        def report(stage, progress, **extra):
            send(prefix + stage, progress, **extra)
    root = cache_dir()
    root.mkdir(exist_ok=True, parents=True, mode=0o700)
    purpose = request.get("options", {}).get("purpose")
    if purpose in ("continuous", "band"):
        if (args.stems or args.vocals_only or request["options"].get("cache") is not False
                or args.start or args.duration):
            raise ValueError("后台分析只接受整曲混音，且必须关闭结果缓存")
        return background_mix(args, root, report, staging, purpose, backend, live_activity=live_activity)
    if purpose is not None:
        raise ValueError("未知拆谱用途")
    from rehearsal.polytrack.activity import recording_activity
    from rehearsal.polytrack.cli import run

    report("检查音频和缓存", .02)
    ranges = lyric_ranges(request.get("lyrics"), args.start * 1000)
    key = fingerprint(args, ranges)
    destination = root / key
    manifest = destination / "manifest.json"
    session = _cached_session(manifest, key) if args.cache else None
    if session is not None:
        if "activity" not in session:
            # Enrich older local results without re-running the separator.
            # Read-only caches remain usable for listening.
            pending = destination / (".activity-" + uuid.uuid4().hex)
            try:
                session["activity"] = recording_activity(destination, session["tracks"], session["leadInMs"])
                pending.write_text(json.dumps(session, ensure_ascii=False, allow_nan=False), encoding="utf-8")
                pending.replace(manifest)
            except (OSError, ValueError, RuntimeError):
                with contextlib.suppress(OSError):
                    pending.unlink(missing_ok=True)
        return manifest
    # Per-job staging prevents partially exported audio from being discovered as a session.
    with _workspace(root, staging) as work:
        if not args.cache:
            (work / ".rhine-temporary").touch()
        rows = []
        def render(tracks, duration):
            rows.extend(render_tracks(work, tracks, duration))
        meta = run(args, work, report=report, render=render,
                   select_lead=lambda voices: guide_index(voices, ranges))
        voices = [r for r in rows if r["id"].startswith("voice_") or r["id"] == "vocals"]
        lead_id = meta["lead_id"]
        if meta["vocal_state"] != "vocals":
            lead_id = ""
            for row in voices:
                row["label"] = "人声候选" if not row["notes"] else row["label"] + "（待确认）"
        elif not lead_id:
            lead_id = max(voices, key=lambda r: sum((n[2]-n[1])*n[3] for n in r["notes"]), default={}).get("id", "")
        elif len(voices) > 1:
            for row in voices:
                if row["id"] == lead_id:
                    row["label"] += " · 主旋律"
        data = dict(version=FORMAT, fingerprint=key, original="original.wav", tracks=rows,
                    chords=meta["chords"], strings=args.strings,
                    vocalState=meta["vocal_state"], acousticState=meta["acoustic_state"],
                    dynamicLead=bool(meta["lead_id"] and len(voices) > 1),
                    startMs=args.start*1000, durationMs=meta["duration_s"]*1000,
                    leadInMs=meta["audio_lead_in_s"]*1000, bpm=meta["bpm"], leadId=lead_id,
                    beat0Ms=meta["beat0_s"]*1000, cache=args.cache)
        if args.model:
            data.update(model=args.model, **backend)
        report("检测声部演奏时段", .96)
        data["activity"] = recording_activity(work, rows, data["leadInMs"])
        report("校验分轨文件", .98)
        (work / "manifest.json").write_text(json.dumps(data, ensure_ascii=False, allow_nan=False),
                                            encoding="utf-8")
        if not args.cache:
            destination = _publish_temporary(work, root, staging)
        else:
            if destination.exists() or destination.is_symlink():
                # Another worker may have repaired this entry during analysis.
                if _cached_session(manifest, key) is not None:
                    return manifest
                # Rename this hash's corrupt entry itself, never a resolved
                # symlink target. The staging directory reclaims it on exit.
                destination.rename(work.parent / "invalid")
            work.rename(destination)
    return destination / "manifest.json"


def main(path, protocol=None):
    job = ""

    def send(kind, **fields):
        event = dict(v=1, type="analysis." + kind, job=job, **fields)
        line = json.dumps(event, ensure_ascii=True, separators=(",", ":"))
        # Do not truncate any part's history. For exceptionally long tracks
        # keep sending regular progress and let ready deliver the full manifest.
        if "activity" in event and len(line) >= 64 * 1024 - 2:
            del event["activity"]
            line = json.dumps(event, ensure_ascii=True, separators=(",", ":"))
        print(line, file=protocol or sys.__stdout__, flush=True)

    def report(stage, progress, **extra):
        send("progress", stage=stage, progress=progress, **extra)

    try:
        request = json.loads(Path(path).read_text(encoding="utf-8"))
        if not isinstance(request, dict) or not isinstance(request.get("job"), str) or not request["job"]:
            raise ValueError("缺少分析任务编号")
        job = request["job"]
        with contextlib.redirect_stdout(sys.stderr):
            target = analyze(request, report, staging=Path(path).parent, live_activity=True)
        session = json.loads(target.read_text(encoding="utf-8"))
        send("ready", manifest=str(target), leadId=guide_for_lyrics(session, request.get("lyrics")))
        return 0
    except Exception as exc:
        send("error", message=str(exc)[:450] or type(exc).__name__)
        return 1


if __name__ == "__main__":
    with _protocol:
        if sys.argv[1:2] == ["--listen"]:
            export_player(Path(sys.argv[2]), sys.argv[3] if len(sys.argv) > 3 else "")
        else:
            sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "", _protocol))
