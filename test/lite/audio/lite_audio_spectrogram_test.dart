import 'dart:typed_data';

import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_ports.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_spectrogram.dart';

Uint8List _encodedFrame({
  required Uint8List raw,
  required Uint8List output,
  bool hasRaw = true,
  bool hasOutput = true,
}) {
  final ByteData data = ByteData(36 + kLiteAudioSpectrogramBins * 2);
  data.setUint32(0, 0x50534852, Endian.little);
  data.setUint16(4, 1, Endian.little);
  data.setUint16(6, kLiteAudioSpectrogramBins, Endian.little);
  data.setUint32(8, 96000, Endian.little);
  data.setUint32(12, 96000, Endian.little);
  data.setUint64(16, 12, Endian.little);
  data.setUint64(24, 9, Endian.little);
  final Uint8List bytes = data.buffer.asUint8List();
  bytes[32] = hasRaw ? 1 : 0;
  bytes[33] = hasOutput ? 1 : 0;
  bytes.setRange(36, 36 + raw.length, raw);
  bytes.setRange(
    36 + kLiteAudioSpectrogramBins,
    36 + kLiteAudioSpectrogramBins + output.length,
    output,
  );
  return bytes;
}

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  test('spectrogram frame decodes the native binary protocol', () {
    final Uint8List raw = Uint8List(kLiteAudioSpectrogramBins);
    final Uint8List output = Uint8List(kLiteAudioSpectrogramBins);
    raw[8] = 120;
    output[40] = 200;
    final LiteAudioSpectrogramFrame? frame =
        LiteAudioSpectrogramFrame.tryDecode(
          _encodedFrame(raw: raw, output: output),
        );
    expect(frame, isNotNull);
    expect(frame!.rawSampleRate, 96000);
    expect(frame.rawSequence, 12);
    expect(frame.outputSequence, 9);
    expect(frame.rawColumn![8], 120);
    expect(frame.outputColumn![40], 200);
    expect(
      LiteAudioSpectrogramFrame.tryDecode(
        _encodedFrame(
          raw: raw,
          output: output,
          hasRaw: false,
          hasOutput: false,
        ),
      )!.rawColumn,
      isNull,
    );
    expect(LiteAudioSpectrogramFrame.tryDecode(Uint8List(8)), isNull);
  });

  test('spectrogram history rolls over and orders columns newest first', () {
    final LiteAudioSpectrogramHistory history = LiteAudioSpectrogramHistory(
      columns: 2,
      bins: 2,
    );
    expect(history.isEmpty, isTrue);
    expect(history.add(Uint8List.fromList(<int>[1, 2])), isTrue);
    expect(history.add(Uint8List.fromList(<int>[3, 4])), isTrue);
    expect(history.add(Uint8List.fromList(<int>[5, 6])), isTrue);
    expect(history.length, 2);
    expect(history.valueAtAge(0, 0), 5);
    expect(history.valueAtAge(0, 1), 6);
    expect(history.valueAtAge(1, 0), 3);
    expect(history.valueAtAge(1, 1), 4);
    expect(history.add(Uint8List.fromList(<int>[7])), isFalse);
    history.clear();
    expect(history.isEmpty, isTrue);
    expect(history.valueAtAge(0, 0), 0);
  });

  test(
    'MethodChannel spectrogram port forwards activation and frame',
    () async {
      const MethodChannel channel = MethodChannel(liteAudioChannelName);
      final List<MethodCall> calls = <MethodCall>[];
      final Uint8List raw = Uint8List(kLiteAudioSpectrogramBins);
      final Uint8List output = Uint8List(kLiteAudioSpectrogramBins);
      raw[3] = 42;
      output[4] = 99;
      TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
          .setMockMethodCallHandler(channel, (MethodCall call) async {
            calls.add(call);
            if (call.method == 'audioSpectrogramSetActive') return true;
            if (call.method == 'audioSpectrogramFrame') {
              return _encodedFrame(raw: raw, output: output);
            }
            return null;
          });
      addTearDown(() {
        TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
            .setMockMethodCallHandler(channel, null);
      });

      final MethodChannelLiteAudioSpectrogram port =
          MethodChannelLiteAudioSpectrogram();
      expect(await port.setActive(active: true), isTrue);
      final LiteAudioSpectrogramFrame? frame = await port.nextFrame();
      expect(frame?.rawColumn?[3], 42);
      expect(frame?.outputColumn?[4], 99);
      expect(calls.map((MethodCall call) => call.method), <String>[
        'audioSpectrogramSetActive',
        'audioSpectrogramFrame',
      ]);
    },
  );
}
