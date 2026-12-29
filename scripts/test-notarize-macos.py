"""离线验证 macOS 发布流程，不调用钥匙串或 Apple 服务。"""

import json
import os
import runpy
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

release = runpy.run_path(str(Path(__file__).with_name("notarize-macos.py")))


class NotarizationTests(unittest.TestCase):
    def test_credentials_mode(self):
        with patch.dict(os.environ, {}, clear=True):
            self.assertEqual(
                release["notary_credentials"]("test-profile"),
                ["--keychain-profile", "test-profile"],
            )
        api_env = {
            "RHINE_NOTARY_KEY_PATH": "/tmp/AuthKey.p8",
            "RHINE_NOTARY_KEY_ID": "KEY1234567",
            "RHINE_NOTARY_ISSUER_ID": "00000000-0000-0000-0000-000000000000",
        }
        with patch.dict(os.environ, api_env, clear=True):
            self.assertEqual(
                release["notary_credentials"]("test-profile"),
                [
                    "--key",
                    "/tmp/AuthKey.p8",
                    "--key-id",
                    "KEY1234567",
                    "--issuer",
                    "00000000-0000-0000-0000-000000000000",
                ],
            )
        with patch.dict(os.environ, {"RHINE_NOTARY_KEY_ID": "KEY1234567"}, clear=True):
            with self.assertRaises(SystemExit):
                release["notary_credentials"]("test-profile")

    def test_submission_status(self):
        # 隔离宿主环境中的公证凭据变量，避免 CI 残留半套 API Key 变量触发误报退出。
        with patch.dict(os.environ, {}, clear=True):
            for status in ("Accepted", "Invalid", "In Progress"):
                with self.subTest(status=status), tempfile.TemporaryDirectory() as directory:
                    work = Path(directory)

                    def notarytool(args, **kwargs):
                        if args[2] == "submit":
                            json.dump({"id": "example", "status": status}, kwargs["stdout"])
                        return subprocess.CompletedProcess(args, 0)

                    with patch("subprocess.run", side_effect=notarytool) as calls:
                        if status == "Accepted":
                            release["submit"](work, "test-profile")
                        else:
                            with self.assertRaises(SystemExit):
                                release["submit"](work, "test-profile")
                        self.assertEqual(calls.call_count, 2 if status == "Invalid" else 1)
                        if status == "Invalid":
                            args = calls.call_args.args[0]
                            self.assertEqual(args[:4], ("xcrun", "notarytool", "log", "example"))
                            self.assertEqual(args[-1], work / "notary-log.json")

    def test_gatekeeper_failure_preserves_previous_archive(self):
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            destination = work / "release.zip"
            destination.write_bytes(b"previous")
            (work / "stapled.zip").write_bytes(b"unverified")

            def reject(args, **kwargs):
                if args[0] == "spctl":
                    raise subprocess.CalledProcessError(1, args)

            with (
                patch("subprocess.run", side_effect=reject),
                self.assertRaises(subprocess.CalledProcessError),
            ):
                release["finish"](work / "Sample.app", destination)
            self.assertEqual(destination.read_bytes(), b"previous")


if __name__ == "__main__":
    unittest.main()
