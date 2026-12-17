"""Exercise model choice, DirectML setup and the four-second ONNX interface offline."""

import hashlib
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import numpy as np
import onnxruntime as ort

from rehearsal.polytrack import audio, cli, demucs_onnx, roformer_onnx as model


class RoFormerTests(unittest.TestCase):
    def test_weights_local_override_and_checksum(self):
        with tempfile.TemporaryDirectory() as root, patch.dict(
            os.environ, POLYTRACK_MODELS=root, DESKPET_ROFORMER_MODEL=""
        ):
            os.environ.pop("RHINE_ROFORMER_MODEL", None)
            with self.assertRaisesRegex(FileNotFoundError, r"Hugging Face .*hf-mirror.*bs_roformer_sw_6stem_fp16"):
                model.model_path()
            path = Path(root) / model.ROFORMER_FILE
            path.write_bytes(b"test")
            with self.assertRaisesRegex(ValueError, "校验"):
                model.model_path()
            with patch.object(model, "ROFORMER_SHA", hashlib.sha256(b"test").hexdigest()):
                self.assertEqual(model.model_path(), path)
                os.environ["DESKPET_ROFORMER_MODEL"] = "relative.onnx"
                with self.assertRaisesRegex(ValueError, "绝对路径"):
                    model.model_path()
                custom = Path(root) / "custom.onnx"
                os.environ["DESKPET_ROFORMER_MODEL"] = str(custom)
                with self.assertRaisesRegex(FileNotFoundError, "DESKPET_ROFORMER_MODEL"):
                    model.model_path()
                path.rename(custom)
                self.assertEqual(model.model_path(), custom)
                os.environ["RHINE_ROFORMER_MODEL"] = "relative.onnx"
                with self.assertRaisesRegex(ValueError, "RHINE_ROFORMER_MODEL"):
                    model.model_path()

    def test_mixed_input_dispatch(self):
        wave = np.ones((12000, 2), "f")
        with patch.object(model, "model_path", return_value="bs.onnx"), \
                patch.object(model, "separate", return_value={}) as separate, \
                patch("rehearsal.polytrack.pitch.demucs_graph") as graph:
            self.assertEqual(audio.separate(wave, "dml", model="roformer"), {})
            separate.assert_called_once_with(wave, "dml", "bs.onnx", None)
            with self.assertRaises(ValueError):
                audio.separate(wave, model="unknown")
            graph.assert_not_called()

    def test_cli_forwards_explicit_selection(self):
        with tempfile.TemporaryDirectory() as root, patch.object(cli, "decode", return_value="mix"), \
                patch.object(cli, "separate", side_effect=InterruptedError()) as separate, \
                patch("sys.stderr"):
            with self.assertRaises(SystemExit):
                cli.main(["input.wav", "-o", str(Path(root) / "out"), "--model", "roformer", "--device", "dml"])
            self.assertEqual(separate.call_args.args[:2], ("mix", "dml"))
            self.assertEqual(separate.call_args.kwargs, {"model": "roformer"})

    def test_identity_across_short_and_partial_chunks(self):
        class Identity:
            @staticmethod
            def run(names, feeds):
                if names != ["out_spec_real", "out_spec_imag"]:
                    raise AssertionError(names)
                return [np.broadcast_to(feeds[key][:, None], (1, 6, 2, 1025, 345))
                        for key in ("spec_real", "spec_imag")]

        data = np.random.default_rng(21).uniform(-1, 1, (model.SEGMENT + model.STRIDE + 121, 2)).astype("f")
        with patch.object(model, "_session", return_value=Identity()):
            for x in (data[:22051], data):
                progress = []
                out = model.separate(x, "dml", None, progress.append)
                self.assertEqual(tuple(out), ("bass", "drums", "other", "vocals", "guitar", "piano"))
                self.assertEqual(progress, sorted(set(progress)))
                self.assertEqual(progress[-1], 1.)
                for stem in out.values():
                    self.assertTrue(stem.flags.c_contiguous)
                    np.testing.assert_allclose(stem, x, atol=1.e-6)

    def test_silence_and_bad_input(self):
        progress = []
        with patch.object(model, "_session") as create:
            silence = model.separate(np.zeros((12000, 2)), "cpu", None, progress.append)
            self.assertEqual(progress, [1.])
            self.assertTrue(all(not np.any(y) for y in silence.values()))
            for x in (np.zeros(20), np.zeros((1, 2)), np.zeros((12, 3)), np.full((10, 2), np.nan)):
                with self.assertRaises(ValueError):
                    model.separate(x, "cpu", None)
            create.assert_not_called()


class DirectMLTests(unittest.TestCase):
    def test_device_and_graph_fusion_policy(self):
        ep = "DmlExecutionProvider"
        with patch.dict(os.environ, RHINE_DML_ADAPTER="1", DESKPET_DML_ADAPTER="2"), \
                patch.object(ort, "get_available_providers", return_value=[ep, "CPUExecutionProvider"]), \
                patch.object(ort, "InferenceSession") as create:
            create.return_value.get_providers.return_value = [ep, "CPUExecutionProvider"]
            demucs_onnx._session(b"test", "dml")
            args, kwargs = create.call_args
            self.assertEqual(args[0], b"test")
            self.assertFalse(args[1].enable_mem_pattern)
            self.assertEqual(args[1].execution_mode, ort.ExecutionMode.ORT_SEQUENTIAL)
            self.assertEqual(args[1].get_session_config_entry("ep.dml.disable_graph_fusion"), "1")
            self.assertEqual(kwargs["providers"][0], (ep, {"device_id": "1"}))
            create.return_value.disable_fallback.assert_called_once()
            del os.environ["RHINE_DML_ADAPTER"]
            self.assertEqual(demucs_onnx.dml_adapter(), "2")
            os.environ["DESKPET_DML_ADAPTER"] = "-1"
            with self.assertRaisesRegex(ValueError, "DESKPET_DML_ADAPTER"):
                demucs_onnx._session("test.onnx", "dml")

    def test_missing_directml_and_cpu_only_fallback(self):
        with patch.dict(os.environ, DESKPET_DML_ADAPTER="0"), \
                patch.object(ort, "get_available_providers", return_value=["CPUExecutionProvider"]) as available, \
                patch.object(ort, "InferenceSession") as create:
            with self.assertRaises(ValueError):
                demucs_onnx._session("test.onnx", "dml")
            create.assert_not_called()
            available.return_value = ["DmlExecutionProvider", "CPUExecutionProvider"]
            create.return_value.get_providers.return_value = ["CPUExecutionProvider"]
            with self.assertRaisesRegex(RuntimeError, "DirectML"):
                demucs_onnx._session("test.onnx", "dml")
