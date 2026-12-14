"""Check provider selection on a CPU-only test machine."""
from argparse import Namespace
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import numpy as np
import soundfile as sf

from rehearsal.tools import benchmark_gpu as gpu


class BenchmarkGPU(unittest.TestCase):
    def test_missing_backend_must_not_measure_cpu(self):
        with patch.object(gpu.ort, "get_available_providers", return_value=["CPUExecutionProvider"]):
            with self.assertRaisesRegex(RuntimeError, "unavailable"):
                gpu.session("unused", "cuda", 0)

    def test_directml_options_and_device(self):
        ep = "DmlExecutionProvider"
        with patch.object(gpu.ort, "get_available_providers", return_value=[ep]), \
                patch.object(gpu.ort, "InferenceSession") as create:
            create.return_value.get_providers.return_value = [ep, "CPUExecutionProvider"]
            gpu.session("unused", "dml", 1)
            create.return_value.disable_fallback.assert_called_once()
            args, kwargs = create.call_args
            self.assertFalse(args[1].enable_mem_pattern)
            self.assertEqual(args[1].execution_mode, gpu.ort.ExecutionMode.ORT_SEQUENTIAL)
            self.assertEqual(args[1].get_session_config_entry("ep.dml.disable_graph_fusion"), "1")
            self.assertEqual(kwargs["providers"][0], (ep, {"device_id": "1"}))

    def test_initialization_failure_must_not_measure_cpu(self):
        with patch.object(gpu.ort, "get_available_providers", return_value=["CUDAExecutionProvider"]), \
                patch.object(gpu.ort, "InferenceSession") as create:
            create.return_value.get_providers.return_value = ["CPUExecutionProvider"]
            with self.assertRaisesRegex(RuntimeError, "refusing CPU-only"):
                gpu.session("unused", "cuda", 0)

    def test_compact_cuda_avoids_padded_allocations_and_tf32(self):
        ep = "CUDAExecutionProvider"
        with patch.object(gpu.ort, "get_available_providers", return_value=[ep]), \
                patch.object(gpu.ort, "InferenceSession") as create:
            create.return_value.get_providers.return_value = [ep, "CPUExecutionProvider"]
            gpu.session("unused", "cuda", 0, compact=True)
            args, kwargs = create.call_args
            self.assertFalse(args[1].enable_mem_pattern)
            settings = kwargs["providers"][0][1]
            self.assertEqual(settings["use_tf32"], "0")
            self.assertEqual(settings["arena_extend_strategy"], "kSameAsRequested")

    def test_worker_uses_requested_model_and_backend(self):
        with TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / "song.wav"
            sf.write(source, np.full((12000, 2), .1, dtype="f"), 44100)
            for backend, label in (("dml", "DirectML"), ("cuda", "CUDA")):
                args = Namespace(input=source, model=root / "model.onnx", title="Test", backend=backend,
                                 adapter=1, compact=backend == "cuda", dml_fusion=False)
                with self.subTest(backend=backend), patch("sys.stderr"), \
                        patch.object(gpu, "session") as create, patch.object(gpu.roformer, "predict") as predict:
                    predict.return_value = np.zeros((6, 2, gpu.roformer.SEGMENT), dtype="f")
                    result = gpu.measure(args, root)
                    create.assert_called_once_with(args.model, backend, 1, compact=args.compact, dml_fusion=False)
                    self.assertEqual(result["model"], "roformer")
                    self.assertEqual(result["backendLabel"], label)
                    self.assertEqual(result["frames"], 12000)
