"""Exercise model choice, DirectML setup and the four-second ONNX interface offline."""

import hashlib
import io
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from urllib.parse import urlsplit

import numpy as np
import onnxruntime as ort

from rehearsal.polytrack import audio, cli, demucs_onnx, roformer_onnx as model


class ModelDownloadTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.path = self.root / model.ROFORMER_FILE
        self.enterContext(patch.dict(os.environ, POLYTRACK_MODELS=str(self.root),
                                     POLYTRACK_OFFLINE="0", DESKPET_ROFORMER_MODEL=""))
        os.environ.pop("RHINE_ROFORMER_MODEL", None)
        self.data = b"test"
        self.enterContext(patch.object(model, "ROFORMER_SIZE", len(self.data)))
        self.enterContext(patch.object(model, "ROFORMER_SHA", hashlib.sha256(self.data).hexdigest()))
        self.download = self.enterContext(patch("urllib.request.urlopen", side_effect=AssertionError))

    def test_weights_local_override_and_checksum(self):
        with patch.dict(os.environ, POLYTRACK_OFFLINE="1"):
            with self.assertRaises(FileNotFoundError):
                model.model_path()
        self.path.write_bytes(b"fake")
        with self.assertRaisesRegex(ValueError, "校验"):
            model.model_path()
        self.path.write_bytes(self.data)
        self.assertEqual(model.model_path(), self.path)
        os.environ["DESKPET_ROFORMER_MODEL"] = "relative.onnx"
        with self.assertRaisesRegex(ValueError, "绝对路径"):
            model.model_path()
        custom = self.root / "custom.onnx"
        os.environ["DESKPET_ROFORMER_MODEL"] = str(custom)
        with self.assertRaisesRegex(FileNotFoundError, "DESKPET_ROFORMER_MODEL"):
            model.model_path()
        self.path.rename(custom)
        self.assertEqual(model.model_path(), custom)
        os.environ["RHINE_ROFORMER_MODEL"] = "relative.onnx"
        with self.assertRaisesRegex(ValueError, "RHINE_ROFORMER_MODEL"):
            model.model_path()
        self.download.assert_not_called()

    def test_download_once_and_reuse_verified_file(self):
        self.download.side_effect = [io.BytesIO(self.data)]
        progress = []
        self.assertEqual(model.model_path(progress.append), self.path)
        self.assertEqual(progress, [{"received": 0, "total": 4}, {"received": 4, "total": 4}])
        self.assertEqual(self.path.read_bytes(), self.data)
        progress.clear()
        self.assertEqual(model.model_path(progress.append), self.path)
        self.assertFalse(progress)
        self.download.assert_called_once()
        url = urlsplit(self.download.call_args.args[0])
        self.assertEqual((url.scheme, url.hostname), ("https", "huggingface.co"))
        self.assertTrue(url.path.endswith("/resolve/main/" + model.ROFORMER_FILE))

    def test_insufficient_space_does_not_start_download(self):
        with patch.object(model.shutil, "disk_usage") as usage:
            usage.return_value.free = model.ROFORMER_SIZE - 1
            with self.assertRaisesRegex(OSError, "空间不足"):
                model.model_path()
        self.download.assert_not_called()
        self.assertFalse(self.path.exists())

    def test_partial_transfer_resets_on_retry(self):
        self.download.side_effect = [io.BytesIO(self.data[:2]), io.BytesIO(self.data)]
        progress = []
        self.assertEqual(model.model_path(progress.append), self.path)
        self.assertEqual(progress, [dict(received=n, total=4) for n in (0, 2, 0, 4)])

    def test_automatic_fallback_on_timeout_or_invalid_data(self):
        for first in (TimeoutError(), io.BytesIO(b"fake"), io.BytesIO(self.data + b"!")):
            with self.subTest(first=first):
                self.download.reset_mock()
                self.download.side_effect = [first, io.BytesIO(self.data)]
                progress = []
                self.assertEqual(model.model_path(progress.append).read_bytes(), self.data)
                self.assertEqual([e["received"] for e in progress], [0, 0, 4])
                self.assertTrue(all(e["total"] == 4 for e in progress))
                urls = [urlsplit(call.args[0]) for call in self.download.call_args_list]
                self.assertEqual([url.hostname for url in urls], ["huggingface.co", "hf-mirror.com"])
                self.assertEqual(urls[0].path, urls[1].path)
                self.assertEqual(list(self.root.iterdir()), [self.path])
                self.path.unlink()

    def test_all_sources_failed_without_publishing_partial_weights(self):
        self.download.side_effect = [io.BytesIO(b"bad"), OSError("hf-mirror.com unreachable")]
        with self.assertRaisesRegex(RuntimeError, "下载") as error:
            model.model_path()
        self.assertNotRegex(str(error.exception), r"(?i)hugging|hf-mirror")
        self.assertEqual(self.download.call_count, 2)
        self.assertEqual(list(self.root.iterdir()), [])


class RoFormerTests(unittest.TestCase):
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
            self.assertEqual(separate.call_args.kwargs["model"], "roformer")
            self.assertTrue(callable(separate.call_args.kwargs["on_download"]))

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
