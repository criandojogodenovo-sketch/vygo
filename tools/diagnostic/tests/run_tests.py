"""Testes unitários da suite de diagnóstico (não executam emulador).

    python3 tools/diagnostic/tests/run_tests.py

Fixtures são SINTÉTICAS e marcadas como tal; validam apenas parser,
classificação de erros e avaliação de checkpoints — nunca substituem
validação em dispositivo real.
"""
from __future__ import annotations

import os
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
PKG = HERE.parent / "python"
sys.path.insert(0, str(PKG))

from vygodiag import logparse, checkpoints, apkgate, inventory  # noqa: E402

FIX = HERE / "fixtures"


def _read(name: str) -> str:
    return (FIX / name).read_text(encoding="utf-8")


def _records(name: str):
    return logparse.parse_text(_read(name))


class TestParserCrashLoad(unittest.TestCase):
    def setUp(self):
        self.records = _records("crash_load_library.txt")
        self.summary = logparse.summarize(self.records)

    def test_unsatisfied_link_categorized(self):
        self.assertIn("unsatisfied_link", self.summary)

    def test_fatal_exception_categorized(self):
        self.assertIn("fatal_exception", self.summary)

    def test_sdl_error_categorized(self):
        self.assertIn("sdl_error", self.summary)

    def test_checkpoint_lib_load_fails(self):
        cps = checkpoints.evaluate(_read("crash_load_library.txt"),
                                    available={"runtime": True})
        by = {c["cp_id"]: c for c in cps}
        self.assertEqual(by["cp-lib-vygo-loaded"]["status"], "FAIL")
        self.assertEqual(by["cp-sdl-main"]["status"], "MISSING")


class TestPartialVulkanCrash(unittest.TestCase):
    def setUp(self):
        self.text = _read("partial_boot_vulkan_crash.txt")
        self.records = logparse.parse_text(self.text)
        self.summary = logparse.summarize(self.records)

    def test_native_signal_and_tombstone(self):
        self.assertIn("native_signal", self.summary)
        self.assertIn("tombstone", self.summary)

    def test_surface_checkpoint_fails(self):
        cps = checkpoints.evaluate(self.text, available={"runtime": True})
        by = {c["cp_id"]: c for c in cps}
        self.assertEqual(by["cp-surface"]["status"], "FAIL")
        self.assertEqual(by["cp-sdl-main"]["status"], "PASS")
        self.assertEqual(by["cp-main-loop"]["status"], "MISSING")


class TestHealthyBoot(unittest.TestCase):
    def setUp(self):
        self.text = _read("healthy_boot.txt")
        self.cps = checkpoints.evaluate(self.text, available={"runtime": True})
        self.by = {c["cp_id"]: c for c in self.cps}

    def test_boot_markers_pass(self):
        for cid in ("cp-sdl-main", "cp-runtime-init", "cp-vulkan-device",
                    "cp-imgui-init", "cp-main-loop",
                    "cp-first-frame", "cp-first-present"):
            self.assertEqual(self.by[cid]["status"], "PASS", cid)

    def test_no_fatal_categories(self):
        summary = logparse.summarize(logparse.parse_text(self.text))
        for bad in ("unsatisfied_link", "fatal_exception", "native_signal",
                    "vulkan_error", "sdl_error"):
            self.assertNotIn(bad, summary)

    def test_verdict_boot_ok(self):
        from vygodiag.report import verdict
        v = verdict(self.cps, {}, "emulator", device_present=True)
        self.assertEqual(v["verdict"], "BOOT_OK")


class TestRuntimeInstrumentationRegression(unittest.TestCase):
    """Regressão 5B.6: falha Runtime.Initialize deve carregar SDL_GetError e VkResult."""

    def setUp(self):
        self.text = _read("runtime_platform_failure.txt")
        self.summary = logparse.summarize(logparse.parse_text(self.text))
        self.cps = checkpoints.evaluate(self.text, available={"runtime": True})
        self.by = {c["cp_id"]: c for c in self.cps}

    def test_sdl_error_with_geterror(self):
        self.assertIn("sdl_error", self.summary)

    def test_numeric_vkresult_categorized(self):
        self.assertIn("vulkan_error", self.summary)

    def test_runtime_and_platform_checkpoints_fail(self):
        self.assertEqual(self.by["cp-runtime-init"]["status"], "FAIL")
        self.assertEqual(self.by["cp-platform-window"]["status"], "FAIL")
        self.assertNotEqual(self.by["cp-main-loop"]["status"], "PASS")


class TestInventoryHonest(unittest.TestCase):
    def test_feasibility_blocks_without_kvm(self):
        inv = inventory.collect()
        self.assertIn("local_emulator_x86_64", inv["feasibility"])
        # O hospedeiro de CI com KVM poderá dar READY; sem KVM, BLOCKED com blockers.
        feas = inv["feasibility"]["local_emulator_x86_64"]
        self.assertIn(feas["verdict"], ("READY", "BLOCKED"))
        if feas["verdict"] == "BLOCKED":
            self.assertTrue(feas["blockers"])


class TestJniNoMethodRegression(unittest.TestCase):
    """Regressão do tombstone 5B.5 (RMX3624, Android 13)."""

    def setUp(self):
        self.text = _read("crash_jni_no_method.txt")
        self.summary = logparse.summarize(logparse.parse_text(self.text))
        self.cps = checkpoints.evaluate(self.text, available={"runtime": True})
        self.by = {c["cp_id"]: c for c in self.cps}

    def test_jni_error_categorized(self):
        self.assertIn("jni_error", self.summary)

    def test_fatal_exception_and_signal(self):
        self.assertIn("fatal_exception", self.summary)
        self.assertIn("native_signal", self.summary)

    def test_jni_and_filesystem_checkpoints_fail(self):
        self.assertEqual(self.by["cp-jni-init"]["status"], "FAIL")
        self.assertEqual(self.by["cp-filesystem"]["status"], "FAIL")

    def test_runtime_never_reached(self):
        self.assertNotEqual(self.by["cp-runtime-init"]["status"], "PASS")


class TestJniSourceAudit(unittest.TestCase):
    """Auditoria estática da bridge: assinaturas JNI corretas e higiene de exceções."""

    def setUp(self):
        root = HERE.parents[2]  # tools/diagnostic/tests -> raiz do repo
        self.src = (root / "runtime/android/vygo_android_jni.cpp").read_text(
            encoding="utf-8")

    def test_external_files_dir_string_signature(self):
        self.assertIn("getExternalFilesDir", self.src)
        self.assertIn("(Ljava/lang/String;)Ljava/io/File;", self.src)
        # a assinatura sem argumento nunca pode ser usada em getExternalFilesDir
        self.assertNotIn('"getExternalFilesDir", "()Ljava/io/File;"', self.src)

    def test_get_files_dir_zero_argument_signature(self):
        self.assertIn('"getFilesDir", "()Ljava/io/File;"', self.src)

    def test_exception_check_clear_present(self):
        self.assertIn("ExceptionCheck", self.src)
        self.assertIn("ExceptionClear", self.src)

    def test_local_refs_released(self):
        self.assertGreaterEqual(self.src.count("DeleteLocalRef"), 10)

    def test_no_pending_exception_after_lookup(self):
        # cada ResolveMethod/GetMethodID deve passar por ClearPending
        self.assertIn("ClearPending(env, name)", self.src)


class TestApkGateOptional(unittest.TestCase):
    def test_real_apk_if_provided(self):
        apk = os.environ.get("VYGO_TEST_APK")
        if not apk or not Path(apk).exists():
            self.skipTest("VYGO_TEST_APK ausente (gate real só com APK)")
        res = apkgate.analyze(apk)
        self.assertIn(res["verdict"], ("GATE_PASS", "GATE_FAIL"))
        self.assertTrue(res["evidence"]["abi_arm64"] is not None)


if __name__ == "__main__":
    unittest.main(verbosity=2)
