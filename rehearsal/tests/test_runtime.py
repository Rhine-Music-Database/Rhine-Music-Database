"""Check the native bootstrap contract and compatibility with existing engines."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from rehearsal import runtime


class RuntimeTests(unittest.TestCase):
    def setUp(self):
        home = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(patch.object(runtime, "HOME", home))
        self.enterContext(patch.dict(os.environ, POLYTRACK_OFFLINE=""))
        self.uv = home / "uv.exe"
        self.uv.touch()

    def test_bootstrap_targets(self):
        data = json.loads((runtime.HERE / "bootstrap.json").read_text(encoding="utf-8"))
        targets = data["platforms"]
        self.assertEqual(set(targets), {"win32-x86_64", "darwin-x86_64", "darwin-arm64",
                                         "linux-x86_64", "linux-arm64"})
        for key, target in targets.items():
            self.assertTrue(target["url"].startswith(
                f'https://github.com/astral-sh/uv/releases/download/{data["version"]}/uv-'))
            self.assertRegex(target["sha256"], "^[a-f0-9]{64}$")
            executable = Path(target["executable"])
            self.assertFalse(executable.is_absolute())
            self.assertNotIn("..", executable.parts)
            self.assertEqual(executable.name, "uv.exe" if key.startswith("win32") else "uv")
            self.assertEqual(target["python"], "3.11" if key == "darwin-x86_64" else "3.12")

    def test_reuse_both_line_endings_even_offline(self):
        lf = (runtime.HERE / "requirements.txt").read_bytes().replace(b"\r\n", b"\n")
        crlf = lf.replace(b"\n", b"\r\n")
        with patch.object(sys, "platform", "win32"):
            windows = runtime._environment()
            self.assertEqual(windows.name, "engine-" + hashlib.sha256(crlf).hexdigest()[:12])
        with patch.object(sys, "platform", "linux"):
            unix = runtime._environment()
            self.assertEqual(unix.name, "engine-" + hashlib.sha256(lf).hexdigest()[:12])
        with patch.object(sys, "platform", "win32"), patch.object(subprocess, "run") as run:
            windows.mkdir()
            (windows / "ready").touch()  # An interrupted install has no interpreter.
            runtime._python(unix).parent.mkdir(parents=True)
            runtime._python(unix).touch()
            runtime._python(unix).chmod(0o700)
            (unix / "ready").touch()
            self.assertEqual(runtime._environment(), unix)
            os.environ["POLYTRACK_OFFLINE"] = "1"
            self.assertEqual(runtime.install(self.uv), 0)
            run.assert_not_called()
            runtime._python(windows).parent.mkdir()
            runtime._python(windows).touch()
            runtime._python(windows).chmod(0o700)
            self.assertEqual(runtime._environment(), windows)

    def test_timeout_and_competing_install_leave_no_ready_marker(self):
        with patch("platform.machine", return_value="x86_64"), patch.object(subprocess, "run") as run:
            with runtime._install_lock(), self.assertRaisesRegex(RuntimeError, "另一个进程"):
                runtime.install(self.uv)
            run.assert_not_called()
            run.side_effect = subprocess.TimeoutExpired("uv", 300)
            with self.assertRaisesRegex(RuntimeError, "超时"):
                runtime.install(self.uv)
            self.assertFalse((runtime._environment() / "ready").exists())
            self.assertEqual(run.call_args.kwargs["timeout"], runtime.INSTALL_TIMEOUT)
            with runtime._install_lock():
                pass

    def test_preparation_fails_closed_and_is_retryable(self):
        with patch.object(sys, "platform", "darwin"), patch("platform.machine", return_value="x86_64"), \
                patch.object(subprocess, "run") as run:
            folder = runtime._environment()
            os.environ["POLYTRACK_OFFLINE"] = "1"
            with self.assertRaisesRegex(RuntimeError, "离线"):
                runtime.install(self.uv)
            os.environ["POLYTRACK_OFFLINE"] = ""
            with self.assertRaises(ValueError):
                runtime.install(Path("uv"))
            run.assert_not_called()
            os.environ["PYTHONHOME"] = os.environ["VIRTUAL_ENV"] = "unrelated"
            run.side_effect = [None, subprocess.CalledProcessError(1, "uv")]
            with self.assertRaises(subprocess.CalledProcessError):
                runtime.install(self.uv)
            self.assertFalse((folder / "ready").exists())
            create, install = run.call_args_list
            self.assertEqual(create.args[0][0], self.uv)
            self.assertEqual(create.args[0][-2:], ["3.11", folder])
            self.assertIn("--managed-python", create.args[0])
            self.assertIn("--only-binary", install.args[0])
            self.assertIn("--require-hashes", install.args[0])
            self.assertEqual(install.kwargs["timeout"], runtime.INSTALL_TIMEOUT)
            self.assertIn(runtime._python(folder), install.args[0])
            self.assertEqual(install.args[0][-1], runtime.HERE / "requirements.txt")
            self.assertNotIn("PYTHONHOME", create.kwargs["env"])
            self.assertNotIn("VIRTUAL_ENV", create.kwargs["env"])
            run.side_effect = None
            runtime._python(folder).parent.mkdir(parents=True)
            runtime._python(folder).touch()
            runtime._python(folder).chmod(0o700)
            self.assertEqual(runtime.install(self.uv), 0)
            self.assertTrue(runtime._ready(folder))
