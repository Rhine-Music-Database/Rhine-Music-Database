import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_fade.dart';

class _Volume {
  double value = 1;
}

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  test('pause fades down then pauses', () async {
    final _Volume volume = _Volume();
    bool paused = false;
    await LiteAudioFade.pause(
      durationMs: 20,
      baseVolume: 1,
      setVolume: (double fraction) async => volume.value = fraction,
      pause: () async => paused = true,
    );
    expect(paused, isTrue);
    expect(volume.value, 1);
  });

  test('resume starts at zero then fades up', () async {
    final _Volume volume = _Volume();
    await LiteAudioFade.resume(
      durationMs: 20,
      baseVolume: 1,
      play: () async => volume.value = 0,
      setVolume: (double fraction) async => volume.value = fraction,
    );
    expect(volume.value, 1);
  });

  test('resume mutes before starting transport', () async {
    final List<String> calls = <String>[];
    await LiteAudioFade.resume(
      durationMs: 20,
      baseVolume: 1,
      play: () async => calls.add('play'),
      setVolume: (double fraction) async =>
          calls.add('volume:${fraction.toStringAsFixed(3)}'),
    );
    expect(
      calls.first,
      'volume:0.000',
      reason: 'the first audible sample after resume must start at zero',
    );
    expect(calls, containsAllInOrder(<String>['volume:0.000', 'play']));
  });

  test('zero duration calls transport immediately', () async {
    bool played = false;
    double? set;
    await LiteAudioFade.resume(
      durationMs: 0,
      baseVolume: 1,
      play: () async => played = true,
      setVolume: (double fraction) async => set = fraction,
    );
    expect(played, isTrue);
    expect(set, 1);
  });

  test('failed pause restores the base volume', () async {
    final _Volume volume = _Volume();
    await expectLater(
      LiteAudioFade.pause(
        durationMs: 20,
        baseVolume: .8,
        setVolume: (double fraction) async => volume.value = fraction,
        pause: () async => throw StateError('pause failed'),
      ),
      throwsA(isA<StateError>()),
    );
    expect(volume.value, .8);
  });

  test('failed resume restores the base volume', () async {
    final _Volume volume = _Volume();
    await expectLater(
      LiteAudioFade.resume(
        durationMs: 20,
        baseVolume: .7,
        play: () async => throw StateError('play failed'),
        setVolume: (double fraction) async => volume.value = fraction,
      ),
      throwsA(isA<StateError>()),
    );
    expect(volume.value, .7);
  });
}
