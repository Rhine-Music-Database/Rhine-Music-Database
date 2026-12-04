# Lite AudioLink Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give LiteMode an independent Android audio link with engine switching, DSP, manual pause/resume fades, and a UAC2 settings surface while leaving FullMode untouched.

**Architecture:** A Lite-only Dart controller owns configuration and routes playback through the existing `BasicAudioPort`; a new Kotlin channel binds Android effects and enumerates/routes USB Audio devices. Settings pages consume the controller and are opened through Lite navigation.

**Tech Stack:** Flutter/Dart, MethodChannel/EventChannel, Kotlin Android AudioEffect/DynamicsProcessing/USB APIs, existing `BasicController` and shared preferences port.

---

### Task 1: Models and persistence
**Files:** Create `lib/lite/audio/lite_audio_models.dart`; Create `test/lite/audio/lite_audio_models_test.dart`.

- [ ] Write failing tests for defaults, clamping, JSON round-trip, changed factory, UAC2 model parsing.
- [ ] Run `flutter test test/lite/audio/lite_audio_models_test.dart`.
- [ ] Implement immutable configuration and parsing.
- [ ] Re-run tests until green; commit `feat(audio): 添加Lite音频配置模型`.

### Task 2: Ports
**Files:** Create `lib/lite/audio/lite_audio_ports.dart`; Create `test/lite/audio/lite_audio_ports_test.dart`.

- [ ] Test JSON normalization, audioSession lookup, DSP apply, UAC2 enumerate/permission/route/format controls, disabled/missing platform behavior.
- [ ] Run targeted test; implement MethodChannel ports; rerun; commit `feat(audio): 添加Lite音频平台端口`.

### Task 3: Controller and fade
**Files:** Create `lib/lite/audio/lite_audio_dsp.dart`, `lib/lite/audio/lite_audio_fade.dart`, `lib/lite/audio/lite_audio_link.dart`; tests `test/lite/audio/lite_audio_dsp_test.dart`, `lite_audio_fade_test.dart`, `lite_audio_link_test.dart`.

- [ ] DSP: merge low/mid/high with graphic EQ, enforce anti-clipping, compute requiresSession and signatures.
- [ ] Fade: Timer-based linear ramp; pause decrements volume, resume increments; manual-only API.
- [ ] Link: load/save JSON, route prepare/play, apply DSP on session, UAC2 state, manual pause/resume fade, crossfade placeholder.
- [ ] TDD each behavior, commit incrementally.

### Task 4: Settings UI
**Files:** Create `lib/lite/audio/pages/lite_audio_settings_page.dart`, `lite_uac2_page.dart`; Modify `lib/lite/pages/lite_settings_page.dart`, `lib/lite/app/lite_app.dart`; tests `test/lite/audio/lite_audio_settings_page_test.dart`, `lite_uac2_page_test.dart`, modify navigation/settings tests.

- [ ] Add `onAudioSettings` and row to existing page.
- [ ] Render all feature groups and UAC2 sections; test row launch, toggles, sliders, device list.
- [ ] Wire controller in LiteApp; Full root imports unchanged.
- [ ] Commit `feat(audio): 添加Lite高级音频设置界面`.

### Task 5: Kotlin platform
**Files:** Create `android/app/src/main/kotlin/rhine/music/database/lite/LiteAudioChannel.kt`; Modify `android/app/src/main/kotlin/rhine/music/database/ModeFlutterActivity.kt`, AndroidManifest.

- [ ] DSP payload application/release; audio session query; USB enumerate/permission/route; format and advanced preference passing.
- [ ] Register only in Lite activity; keep Full activity untouched.
- [ ] Run Kotlin compile through debug Flutter build later.

### Task 6: Verification
- [ ] `flutter test test/lite/audio test/lite/pages/lite_settings_page_test.dart test/lite/navigation/lite_settings_navigation_test.dart`
- [ ] `dart analyze` all new Lite audio files and modified files.
- [ ] `flutter build apk --debug --target=lib/android_entrypoints.dart` (or bundled wrapper if target flag unsupported).
- [ ] Safe adb launch/smoke if device attached; no volume adjustment.
