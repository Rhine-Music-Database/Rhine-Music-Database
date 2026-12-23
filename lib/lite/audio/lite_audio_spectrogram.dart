// [file] lite_audio_spectrogram.dart - 区块索引: [lite-audio-spectrogram-port]
library;

import 'dart:typed_data';

import 'package:flutter/services.dart';

import 'lite_audio_ports.dart' show liteAudioChannelName;

const int kLiteAudioSpectrogramBins = 48;
const int _spectrogramHeaderBytes = 36;
const int _spectrogramMagic = 0x50534852; // little-endian "RHSP"
const int _spectrogramVersion = 1;

/// One poll result from the native dual tap. Either side may carry a new
/// column while the other has none, allowing a small raw/final lead or lag.
class LiteAudioSpectrogramFrame {
  const LiteAudioSpectrogramFrame({
    required this.rawSampleRate,
    required this.outputSampleRate,
    required this.rawSequence,
    required this.outputSequence,
    this.rawColumn,
    this.outputColumn,
  });

  final int rawSampleRate;
  final int outputSampleRate;
  final int rawSequence;
  final int outputSequence;
  final Uint8List? rawColumn;
  final Uint8List? outputColumn;

  static LiteAudioSpectrogramFrame? tryDecode(Object? value) {
    final Uint8List? bytes = switch (value) {
      final Uint8List value => value,
      final ByteData value => value.buffer.asUint8List(
        value.offsetInBytes,
        value.lengthInBytes,
      ),
      _ => null,
    };
    if (bytes == null ||
        bytes.lengthInBytes <
            _spectrogramHeaderBytes + kLiteAudioSpectrogramBins * 2) {
      return null;
    }
    final ByteData data = ByteData.sublistView(bytes);
    if (data.getUint32(0, Endian.little) != _spectrogramMagic ||
        data.getUint16(4, Endian.little) != _spectrogramVersion ||
        data.getUint16(6, Endian.little) != kLiteAudioSpectrogramBins) {
      return null;
    }
    final bool hasRaw = bytes[32] != 0;
    final bool hasOutput = bytes[33] != 0;
    final int rawOffset = _spectrogramHeaderBytes;
    final int outputOffset = rawOffset + kLiteAudioSpectrogramBins;
    return LiteAudioSpectrogramFrame(
      rawSampleRate: data.getUint32(8, Endian.little),
      outputSampleRate: data.getUint32(12, Endian.little),
      rawSequence: data.getUint64(16, Endian.little),
      outputSequence: data.getUint64(24, Endian.little),
      rawColumn: hasRaw
          ? Uint8List.sublistView(
              bytes,
              rawOffset,
              rawOffset + kLiteAudioSpectrogramBins,
            )
          : null,
      outputColumn: hasOutput
          ? Uint8List.sublistView(
              bytes,
              outputOffset,
              outputOffset + kLiteAudioSpectrogramBins,
            )
          : null,
    );
  }
}

/// Fixed-size rolling history for one spectrogram lane.
class LiteAudioSpectrogramHistory {
  LiteAudioSpectrogramHistory({
    this.columns = 64,
    this.bins = kLiteAudioSpectrogramBins,
  }) : assert(columns > 0 && bins > 0),
       _cells = Uint8List(columns * bins);

  final int columns;
  final int bins;
  final Uint8List _cells;
  int _writeIndex = 0;
  int _length = 0;
  int _revision = 0;

  int get writeIndex => _writeIndex;
  int get length => _length;
  int get revision => _revision;
  bool get isEmpty => _length == 0;

  bool add(Uint8List column) {
    if (column.length != bins) return false;
    final int offset = _writeIndex * bins;
    _cells.setRange(offset, offset + bins, column);
    _writeIndex = (_writeIndex + 1) % columns;
    if (_length < columns) _length += 1;
    _revision += 1;
    return true;
  }

  /// `age == 0` is the newest column; older columns increase toward the left.
  int valueAtAge(int age, int bin) {
    if (age < 0 || age >= _length || bin < 0 || bin >= bins) return 0;
    final int slot = (_writeIndex - 1 - age + columns * 2) % columns;
    return _cells[slot * bins + bin];
  }

  void clear() {
    _cells.fillRange(0, _cells.length, 0);
    _writeIndex = 0;
    _length = 0;
    _revision += 1;
  }
}

// [lite-audio-spectrogram-port] LiteAudioSpectrogramPort
abstract interface class LiteAudioSpectrogramPort {
  Future<bool> setActive({required bool active});

  Future<LiteAudioSpectrogramFrame?> nextFrame();
}

class MethodChannelLiteAudioSpectrogram implements LiteAudioSpectrogramPort {
  MethodChannelLiteAudioSpectrogram({MethodChannel? channel})
    : _channel = channel ?? const MethodChannel(liteAudioChannelName);

  final MethodChannel _channel;

  @override
  Future<bool> setActive({required bool active}) async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>(
        'audioSpectrogramSetActive',
        <String, Object?>{'active': active},
      );
      return value == true;
    } on MissingPluginException {
      return false;
    } on PlatformException {
      return false;
    }
  }

  @override
  Future<LiteAudioSpectrogramFrame?> nextFrame() async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>(
        'audioSpectrogramFrame',
      );
      return LiteAudioSpectrogramFrame.tryDecode(value);
    } on MissingPluginException {
      return null;
    } on PlatformException {
      return null;
    }
  }
}
