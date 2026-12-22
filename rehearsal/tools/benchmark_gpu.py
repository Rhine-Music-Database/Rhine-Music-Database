"""Benchmark a local BS-RoFormer-SW graph with the actual rehearsal worker.

Run with python -m rehearsal.tools.benchmark_gpu INPUT WEIGHTS --backend dml
in a dedicated analysis environment. Use --probe for a separate placement
check. No model downloads or persistent session files are needed.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from time import perf_counter
from unittest.mock import patch

import numpy as np
import onnxruntime as ort

from rehearsal.polytrack import cli, roformer_onnx as roformer
from rehearsal import worker
from rehearsal.tools import compare_separators as bench


PROVIDERS = {"dml": "DmlExecutionProvider", "cuda": "CUDAExecutionProvider"}


def session(model, backend, adapter, profile=None, *, compact=False, dml_fusion=False):
    ep = PROVIDERS[backend]
    if ep not in ort.get_available_providers():
        raise RuntimeError(f"{ep} unavailable in this environment")
    options = ort.SessionOptions()
    options.intra_op_num_threads = 6
    options.inter_op_num_threads = 1
    settings = {"device_id": str(adapter)}
    if compact:
        if backend != "cuda":
            raise ValueError("The compact allocation experiment requires CUDA")
        options.enable_mem_pattern = False
        settings.update(arena_extend_strategy="kSameAsRequested", use_tf32="0",
                        cudnn_conv_use_max_workspace="0", cudnn_conv_algo_search="HEURISTIC")
    if backend == "dml":
        options.enable_mem_pattern = False
        options.execution_mode = ort.ExecutionMode.ORT_SEQUENTIAL
        # Graph fusion in onnxruntime-directml 1.24.4 produced incorrect
        # masks for this export on the RTX PRO 1000. Keep it off by default.
        if not dml_fusion:
            options.add_session_config_entry("ep.dml.disable_graph_fusion", "1")
    if profile:
        options.enable_profiling = True
        options.profile_file_prefix = str(profile)
    engine = ort.InferenceSession(str(model), options, providers=[
        (ep, settings), "CPUExecutionProvider"
    ])
    engine.disable_fallback()
    if engine.get_providers()[0] != ep:
        raise RuntimeError(f"Failed to initialize {ep}, refusing CPU-only timing")
    return engine


def probe(args, tmp):
    engine = session(args.model, args.backend, args.adapter, tmp / "placement",
                     compact=args.compact, dml_fusion=args.dml_fusion)
    wave = bench.decode(args.input, args.offset, 4)
    if len(wave) != bench.CHUNK["roformer"]:
        raise ValueError("The selected interval must contain four seconds of audio")
    estimate = bench.predict(engine, wave.T, "roformer")
    profile = json.loads(Path(engine.end_profiling()).read_bytes())
    nodes = Counter(item["args"]["provider"] for item in profile
                    if item.get("cat") == "Node" and item.get("args", {}).get("provider"))
    if not nodes[PROVIDERS[args.backend]]:
        raise RuntimeError("No GPU nodes recorded")
    reference = bench.predict(bench._session(args.model, "cpu"), wave.T, "roformer")
    # Measure agreement, not separation quality. Very quiet stems can have
    # low SI-SDR even for a small absolute difference.
    return dict(placement=nodes, offset=args.offset, cpuAgreementDb={
        name: bench.si_sdr(x, y) for name, x, y in zip(bench.STEMS["roformer"], estimate, reference)
    })


def measure(args, tmp):
    result = {}

    def create(path, device):
        before = perf_counter()
        engine = session(path, device, args.adapter, compact=args.compact, dml_fusion=args.dml_fusion)
        result["sessionSeconds"] = round(perf_counter() - before, 3)
        return engine

    def separate(mix, device, report, *, model, on_download=None):
        if model != "roformer" or device != args.backend:
            raise RuntimeError("Worker selected a different separator or device")
        start = perf_counter()
        stems = roformer.separate(mix, device, args.model, report, session_factory=create)
        if "sessionSeconds" not in result:
            raise ValueError("No GPU inference required for silent input")
        result["separationSeconds"] = round(perf_counter() - start, 3)
        result["frames"] = len(mix)
        result["seconds"] = round(len(mix) / bench.RATE, 6)
        result["rms"] = {k: round(float(np.sqrt(bench.power(v, v) / v.size)), 8)
                         for k, v in stems.items()}
        return stems

    def progress(stage, fraction, **extra):
        print(f"{perf_counter() - start:.3f} {fraction:.3f} {stage}", file=sys.stderr, flush=True)

    request = dict(title=args.title, path=str(args.input),
                   options=dict(mode="mix", model="roformer", device=args.backend, cache=False))
    with patch.object(worker, "cache_dir", return_value=tmp), patch.object(cli, "separate", separate):
        start = perf_counter()
        path = worker.analyze(request, progress)
        result["workerSeconds"] = round(perf_counter() - start, 3)
        data = json.loads(path.read_text(encoding="utf-8"))
        result["model"] = data["model"]
        result["backendLabel"] = data["backendLabel"]
        result["vocalState"] = data["vocalState"]
        result["tracks"] = [r["id"] for r in data["tracks"] if r["audio"]]
        if not (path.parent / data["original"]).is_file() or not all(
                (path.parent / row[key]).is_file() for row in data["tracks"]
                for key in ("audio", "midi") if row[key]):
            raise RuntimeError("Incomplete rehearsal output")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("--title", default="")
    parser.add_argument("--backend", choices=PROVIDERS, required=True)
    parser.add_argument("--adapter", type=int, default=0)
    parser.add_argument("--compact", action="store_true",
                        help="CUDA only: grow the arena on demand and use full FP32")
    parser.add_argument("--dml-fusion", action="store_true",
                        help="Reproduce the DirectML graph fusion error for comparison")
    parser.add_argument("--probe", action="store_true")
    parser.add_argument("--offset", type=float, default=0)
    args = parser.parse_args()
    if (args.dml_fusion and args.backend != "dml") or (args.compact and args.backend != "cuda"):
        parser.error("Select --dml-fusion only for dml and --compact only for cuda")
    with args.model.open("rb") as file:
        if hashlib.file_digest(file, "sha256").hexdigest() != bench.SHA["roformer"]:
            parser.error("Unexpected SHA-256 for BS-RoFormer-SW")
    if args.backend == "cuda" and hasattr(ort, "preload_dlls"):
        # Use NVIDIA runtime wheels when installed; no PyTorch import.
        from importlib.util import find_spec
        if find_spec("nvidia") is not None:
            ort.preload_dlls(directory="")
    with TemporaryDirectory(prefix="rehearsal-benchmark-") as tmp:
        result = (probe if args.probe else measure)(args, Path(tmp))
    result.update(backend=args.backend, adapter=args.adapter, runtime=ort.__version__,
                  compact=args.compact, dmlFusion=args.dml_fusion if args.backend == "dml" else None)
    print(json.dumps(result, allow_nan=False))


if __name__ == "__main__":
    main()
