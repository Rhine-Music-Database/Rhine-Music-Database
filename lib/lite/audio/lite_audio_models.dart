library;

enum LiteAudioEngine { androidManaged, lowLatency, usbDac }

class LiteToneControl {
  const LiteToneControl({this.lowDb = 0, this.midDb = 0, this.highDb = 0});

  final double lowDb;
  final double midDb;
  final double highDb;

  LiteToneControl copyWith({double? lowDb, double? midDb, double? highDb}) =>
      LiteToneControl(
        lowDb: _gain(lowDb ?? this.lowDb),
        midDb: _gain(midDb ?? this.midDb),
        highDb: _gain(highDb ?? this.highDb),
      );

  Map<String, Object?> toJson() => <String, Object?>{
    'lowDb': lowDb,
    'midDb': midDb,
    'highDb': highDb,
  };

  factory LiteToneControl.fromJson(Map<String, Object?> map) => LiteToneControl(
    lowDb: _db(map['lowDb']),
    midDb: _db(map['midDb']),
    highDb: _db(map['highDb']),
  );

  @override
  bool operator ==(Object other) =>
      other is LiteToneControl &&
      other.lowDb == lowDb &&
      other.midDb == midDb &&
      other.highDb == highDb;

  @override
  int get hashCode => Object.hash(lowDb, midDb, highDb);
}

class LiteEqualizerConfig {
  const LiteEqualizerConfig({
    this.enabled = false,
    this.preampDb = 0,
    this.tone = const LiteToneControl(),
  });

  final bool enabled;
  final double preampDb;
  final LiteToneControl tone;

  LiteEqualizerConfig copyWith({
    bool? enabled,
    double? preampDb,
    LiteToneControl? tone,
  }) => LiteEqualizerConfig(
    enabled: enabled ?? this.enabled,
    preampDb: _preamp(preampDb ?? this.preampDb),
    tone: tone ?? this.tone,
  );

  Map<String, Object?> toJson() => <String, Object?>{
    'enabled': enabled,
    'preampDb': preampDb,
    'tone': tone.toJson(),
  };

  factory LiteEqualizerConfig.fromJson(Object? value) {
    final Map<String, Object?> map = _map(value);
    return LiteEqualizerConfig(
      enabled: map['enabled'] == true,
      preampDb: _preamp(_db(map['preampDb'])),
      tone: LiteToneControl.fromJson(_map(map['tone'])),
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteEqualizerConfig &&
      other.enabled == enabled &&
      other.preampDb == preampDb &&
      other.tone == tone;

  @override
  int get hashCode => Object.hash(enabled, preampDb, tone);
}

class LiteCompressorConfig {
  const LiteCompressorConfig({
    this.enabled = false,
    this.thresholdDb = -24,
    this.ratio = 4,
    this.attackMs = 20,
    this.releaseMs = 180,
    this.makeupGainDb = 0,
  });

  final bool enabled;
  final double thresholdDb;
  final double ratio;
  final double attackMs;
  final double releaseMs;
  final double makeupGainDb;

  LiteCompressorConfig copyWith({
    bool? enabled,
    double? thresholdDb,
    double? ratio,
    double? attackMs,
    double? releaseMs,
    double? makeupGainDb,
  }) => LiteCompressorConfig(
    enabled: enabled ?? this.enabled,
    thresholdDb: _clamp(thresholdDb ?? this.thresholdDb, -60, 0),
    ratio: _clamp(ratio ?? this.ratio, 1, 20),
    attackMs: _clamp(attackMs ?? this.attackMs, 0, 500),
    releaseMs: _clamp(releaseMs ?? this.releaseMs, 10, 1000),
    makeupGainDb: _gain(makeupGainDb ?? this.makeupGainDb),
  );

  Map<String, Object?> toJson() => <String, Object?>{
    'enabled': enabled,
    'thresholdDb': thresholdDb,
    'ratio': ratio,
    'attackMs': attackMs,
    'releaseMs': releaseMs,
    'makeupGainDb': makeupGainDb,
  };

  factory LiteCompressorConfig.fromJson(Object? value) {
    final Map<String, Object?> map = _map(value);
    return LiteCompressorConfig(
      enabled: map['enabled'] == true,
      thresholdDb: _clamp(_db(map['thresholdDb']), -60, 0),
      ratio: _clamp(_db(map['ratio']), 1, 20),
      attackMs: _clamp(_db(map['attackMs']), 0, 500),
      releaseMs: _clamp(_db(map['releaseMs']), 10, 1000),
      makeupGainDb: _gain(_db(map['makeupGainDb'])),
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteCompressorConfig &&
      other.enabled == enabled &&
      other.thresholdDb == thresholdDb &&
      other.ratio == ratio &&
      other.attackMs == attackMs &&
      other.releaseMs == releaseMs &&
      other.makeupGainDb == makeupGainDb;

  @override
  int get hashCode => Object.hash(
    enabled,
    thresholdDb,
    ratio,
    attackMs,
    releaseMs,
    makeupGainDb,
  );
}

class LiteLimiterConfig {
  const LiteLimiterConfig({
    this.enabled = false,
    this.inputGainDb = 0,
    this.ceilingDb = -0.3,
    this.releaseMs = 80,
  });

  final bool enabled;
  final double inputGainDb;
  final double ceilingDb;
  final double releaseMs;

  LiteLimiterConfig copyWith({
    bool? enabled,
    double? inputGainDb,
    double? ceilingDb,
    double? releaseMs,
  }) => LiteLimiterConfig(
    enabled: enabled ?? this.enabled,
    inputGainDb: _gain(inputGainDb ?? this.inputGainDb),
    ceilingDb: _clamp(ceilingDb ?? this.ceilingDb, -12, -0.1),
    releaseMs: _clamp(releaseMs ?? this.releaseMs, 10, 500),
  );

  Map<String, Object?> toJson() => <String, Object?>{
    'enabled': enabled,
    'inputGainDb': inputGainDb,
    'ceilingDb': ceilingDb,
    'releaseMs': releaseMs,
  };

  factory LiteLimiterConfig.fromJson(Object? value) {
    final Map<String, Object?> map = _map(value);
    return LiteLimiterConfig(
      enabled: map['enabled'] == true,
      inputGainDb: _gain(_db(map['inputGainDb'])),
      ceilingDb: _clamp(_db(map['ceilingDb']), -12, -0.1),
      releaseMs: _clamp(_db(map['releaseMs']), 10, 500),
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteLimiterConfig &&
      other.enabled == enabled &&
      other.inputGainDb == inputGainDb &&
      other.ceilingDb == ceilingDb &&
      other.releaseMs == releaseMs;

  @override
  int get hashCode => Object.hash(enabled, inputGainDb, ceilingDb, releaseMs);
}

class LiteFxConfig {
  const LiteFxConfig({
    this.enabled = false,
    this.balance = 0,
    this.tempo = 0,
    this.damp = 0,
    this.filterHz = 5000,
    this.delayMs = 20,
    this.size = 0,
    this.mix = 0,
    this.feedback = 0,
    this.width = 1,
  });

  final bool enabled;
  final double balance;
  final double tempo;
  final double damp;
  final double filterHz;
  final double delayMs;
  final double size;
  final double mix;
  final double feedback;
  final double width;

  LiteFxConfig copyWith({
    bool? enabled,
    double? balance,
    double? tempo,
    double? damp,
    double? filterHz,
    double? delayMs,
    double? size,
    double? mix,
    double? feedback,
    double? width,
  }) => LiteFxConfig(
    enabled: enabled ?? this.enabled,
    balance: _clamp(balance ?? this.balance, -1, 1),
    tempo: _clamp(tempo ?? this.tempo, -12, 12),
    damp: _clamp(damp ?? this.damp, 0, 1),
    filterHz: _clamp(filterHz ?? this.filterHz, 100, 20000),
    delayMs: _clamp(delayMs ?? this.delayMs, 0, 500),
    size: _clamp(size ?? this.size, 0, 1),
    mix: _clamp(mix ?? this.mix, 0, 1),
    feedback: _clamp(feedback ?? this.feedback, 0, 1),
    width: _clamp(width ?? this.width, 0, 3),
  );

  Map<String, Object?> toJson() => <String, Object?>{
    'enabled': enabled,
    'balance': balance,
    'tempo': tempo,
    'damp': damp,
    'filterHz': filterHz,
    'delayMs': delayMs,
    'size': size,
    'mix': mix,
    'feedback': feedback,
    'width': width,
  };

  factory LiteFxConfig.fromJson(Object? value) {
    final Map<String, Object?> map = _map(value);
    return LiteFxConfig(
      enabled: map['enabled'] == true,
      balance: _clamp(_db(map['balance']), -1, 1),
      tempo: _clamp(_db(map['tempo']), -12, 12),
      damp: _clamp(_db(map['damp']), 0, 1),
      filterHz: _clamp(_db(map['filterHz']), 100, 20000),
      delayMs: _clamp(_db(map['delayMs']), 0, 500),
      size: _clamp(_db(map['size']), 0, 1),
      mix: _clamp(_db(map['mix']), 0, 1),
      feedback: _clamp(_db(map['feedback']), 0, 1),
      width: _clamp(_db(map['width']), 0, 3),
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteFxConfig &&
      other.enabled == enabled &&
      other.balance == balance &&
      other.tempo == tempo &&
      other.damp == damp &&
      other.filterHz == filterHz &&
      other.delayMs == delayMs &&
      other.size == size &&
      other.mix == mix &&
      other.feedback == feedback &&
      other.width == width;

  @override
  int get hashCode => Object.hash(
    enabled,
    balance,
    tempo,
    damp,
    filterHz,
    delayMs,
    size,
    mix,
    feedback,
    width,
  );
}

class LiteConvolverConfig {
  const LiteConvolverConfig({
    this.enabled = false,
    this.path = '',
    this.mix = .5,
  });

  final bool enabled;
  final String path;
  final double mix;

  LiteConvolverConfig copyWith({bool? enabled, String? path, double? mix}) =>
      LiteConvolverConfig(
        enabled: enabled ?? this.enabled,
        path: path ?? this.path,
        mix: _clamp(mix ?? this.mix, 0, 1),
      );

  Map<String, Object?> toJson() => <String, Object?>{
    'enabled': enabled,
    'path': path,
    'mix': mix,
  };

  factory LiteConvolverConfig.fromJson(Object? value) {
    final Map<String, Object?> map = _map(value);
    return LiteConvolverConfig(
      enabled: map['enabled'] == true,
      path: _text(map['path']),
      mix: _clamp(_db(map['mix']), 0, 1),
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteConvolverConfig &&
      other.enabled == enabled &&
      other.path == path &&
      other.mix == mix;

  @override
  int get hashCode => Object.hash(enabled, path, mix);
}

class LiteFadeConfig {
  const LiteFadeConfig({this.durationMs = 240});

  final int durationMs;

  LiteFadeConfig copyWith({int? durationMs}) => LiteFadeConfig(
    durationMs: (durationMs ?? this.durationMs).clamp(0, 1000),
  );

  Map<String, Object?> toJson() => <String, Object?>{'durationMs': durationMs};

  factory LiteFadeConfig.fromJson(Object? value) => LiteFadeConfig(
    durationMs: _int(_map(value)['durationMs'], 240).clamp(0, 1000),
  );

  @override
  bool operator ==(Object other) =>
      other is LiteFadeConfig && other.durationMs == durationMs;

  @override
  int get hashCode => durationMs.hashCode;
}

enum LiteUac2FormatPreference { highestQuality, compatibility, custom }

class LiteUac2Settings {
  const LiteUac2Settings({
    this.formatPreference = LiteUac2FormatPreference.highestQuality,
    this.bitPerfect = false,
    this.rawStream = false,
    this.dsdHint = false,
    this.experimental = false,
    this.autoReconnect = true,
    this.bufferSize = 2048,
    this.timeoutMs = 5000,
    this.developerDiagnostics = false,
  });

  final LiteUac2FormatPreference formatPreference;
  final bool bitPerfect;
  final bool rawStream;
  final bool dsdHint;
  final bool experimental;
  final bool autoReconnect;
  final int bufferSize;
  final int timeoutMs;
  final bool developerDiagnostics;

  LiteUac2Settings copyWith({
    LiteUac2FormatPreference? formatPreference,
    bool? bitPerfect,
    bool? rawStream,
    bool? dsdHint,
    bool? experimental,
    bool? autoReconnect,
    int? bufferSize,
    int? timeoutMs,
    bool? developerDiagnostics,
  }) => LiteUac2Settings(
    formatPreference: formatPreference ?? this.formatPreference,
    bitPerfect: bitPerfect ?? this.bitPerfect,
    rawStream: rawStream ?? this.rawStream,
    dsdHint: dsdHint ?? this.dsdHint,
    experimental: experimental ?? this.experimental,
    autoReconnect: autoReconnect ?? this.autoReconnect,
    bufferSize: (bufferSize ?? this.bufferSize).clamp(64, 16384),
    timeoutMs: (timeoutMs ?? this.timeoutMs).clamp(500, 30000),
    developerDiagnostics: developerDiagnostics ?? this.developerDiagnostics,
  );

  Map<String, Object?> toJson() => <String, Object?>{
    'formatPreference': formatPreference.name,
    'bitPerfect': bitPerfect,
    'rawStream': rawStream,
    'dsdHint': dsdHint,
    'experimental': experimental,
    'autoReconnect': autoReconnect,
    'bufferSize': bufferSize,
    'timeoutMs': timeoutMs,
    'developerDiagnostics': developerDiagnostics,
  };

  factory LiteUac2Settings.fromJson(Object? value) {
    final Map<String, Object?> map = _map(value);
    return LiteUac2Settings(
      formatPreference: LiteUac2FormatPreference.values.firstWhere(
        (LiteUac2FormatPreference preference) =>
            preference.name == map['formatPreference'],
        orElse: () => LiteUac2FormatPreference.highestQuality,
      ),
      bitPerfect: map['bitPerfect'] == true,
      rawStream: map['rawStream'] == true,
      dsdHint: map['dsdHint'] == true,
      experimental: map['experimental'] == true,
      autoReconnect: map['autoReconnect'] != false,
      bufferSize: _int(map['bufferSize'], 2048).clamp(64, 16384),
      timeoutMs: _int(map['timeoutMs'], 5000).clamp(500, 30000),
      developerDiagnostics: map['developerDiagnostics'] == true,
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteUac2Settings &&
      other.formatPreference == formatPreference &&
      other.bitPerfect == bitPerfect &&
      other.rawStream == rawStream &&
      other.dsdHint == dsdHint &&
      other.experimental == experimental &&
      other.autoReconnect == autoReconnect &&
      other.bufferSize == bufferSize &&
      other.timeoutMs == timeoutMs &&
      other.developerDiagnostics == developerDiagnostics;

  @override
  int get hashCode => Object.hash(
    formatPreference,
    bitPerfect,
    rawStream,
    dsdHint,
    experimental,
    autoReconnect,
    bufferSize,
    timeoutMs,
    developerDiagnostics,
  );
}

class LiteAudioConfig {
  const LiteAudioConfig({
    this.engine = LiteAudioEngine.androidManaged,
    this.eq = const LiteEqualizerConfig(),
    this.graphicEq = const <double>[],
    this.compressor = const LiteCompressorConfig(),
    this.limiter = const LiteLimiterConfig(),
    this.fx = const LiteFxConfig(),
    this.convolver = const LiteConvolverConfig(),
    this.extendedVolume = 1,
    this.antlClip = false,
    this.fade = const LiteFadeConfig(),
    this.uac2 = const LiteUac2Settings(),
  });

  final LiteAudioEngine engine;
  final LiteEqualizerConfig eq;
  final List<double> graphicEq;
  final LiteCompressorConfig compressor;
  final LiteLimiterConfig limiter;
  final LiteFxConfig fx;
  final LiteConvolverConfig convolver;
  final double extendedVolume;
  final bool antlClip;
  final LiteFadeConfig fade;
  final LiteUac2Settings uac2;

  LiteAudioConfig copyWith({
    LiteAudioEngine? engine,
    LiteEqualizerConfig? eq,
    List<double>? graphicEq,
    LiteCompressorConfig? compressor,
    LiteLimiterConfig? limiter,
    LiteFxConfig? fx,
    LiteConvolverConfig? convolver,
    double? extendedVolume,
    bool? antlClip,
    LiteFadeConfig? fade,
    LiteUac2Settings? uac2,
  }) => LiteAudioConfig(
    engine: engine ?? this.engine,
    eq: eq == null
        ? this.eq
        : LiteEqualizerConfig(
          enabled: eq.enabled,
          preampDb: _preamp(eq.preampDb),
          tone: LiteToneControl(
            lowDb: _gain(eq.tone.lowDb),
            midDb: _gain(eq.tone.midDb),
            highDb: _gain(eq.tone.highDb),
          ),
        ),
    graphicEq: _gains(graphicEq ?? this.graphicEq),
    compressor: compressor == null
        ? this.compressor
        : LiteCompressorConfig(
          enabled: compressor.enabled,
          thresholdDb: _clamp(compressor.thresholdDb, -60, 0),
          ratio: _clamp(compressor.ratio, 1, 20),
          attackMs: _clamp(compressor.attackMs, 0, 500),
          releaseMs: _clamp(compressor.releaseMs, 10, 1000),
          makeupGainDb: _gain(compressor.makeupGainDb),
        ),
    limiter: limiter == null
        ? this.limiter
        : LiteLimiterConfig(
          enabled: limiter.enabled,
          inputGainDb: _gain(limiter.inputGainDb),
          ceilingDb: _clamp(limiter.ceilingDb, -12, -0.1),
          releaseMs: _clamp(limiter.releaseMs, 10, 500),
        ),
    fx: fx == null
        ? this.fx
        : LiteFxConfig(
          enabled: fx.enabled,
          balance: _clamp(fx.balance, -1, 1),
          tempo: _clamp(fx.tempo, -12, 12),
          damp: _clamp(fx.damp, 0, 1),
          filterHz: _clamp(fx.filterHz, 100, 20000),
          delayMs: _clamp(fx.delayMs, 0, 500),
          size: _clamp(fx.size, 0, 1),
          mix: _clamp(fx.mix, 0, 1),
          feedback: _clamp(fx.feedback, 0, 1),
          width: _clamp(fx.width, 0, 3),
        ),
    convolver: convolver == null
        ? this.convolver
        : LiteConvolverConfig(
          enabled: convolver.enabled,
          path: convolver.path,
          mix: _clamp(convolver.mix, 0, 1),
        ),
    extendedVolume: _clamp(extendedVolume ?? this.extendedVolume, 1, 2),
    antlClip: antlClip ?? this.antlClip,
    fade: fade == null
        ? this.fade
        : LiteFadeConfig(durationMs: fade.durationMs.clamp(0, 1000)),
    uac2: uac2 ?? this.uac2,
  );

  Map<String, Object?> toJson() => <String, Object?>{
    'engine': engine.name,
    'eq': eq.toJson(),
    'graphicEq': graphicEq,
    'compressor': compressor.toJson(),
    'limiter': limiter.toJson(),
    'fx': fx.toJson(),
    'convolver': convolver.toJson(),
    'extendedVolume': extendedVolume,
    'antiClip': antlClip,
    'fade': fade.toJson(),
    'uac2': uac2.toJson(),
  };

  factory LiteAudioConfig.fromJson(Object? value) {
    final Map<String, Object?> map = _map(value);
    return LiteAudioConfig(
      engine: LiteAudioEngine.values.firstWhere(
        (LiteAudioEngine engine) => engine.name == map['engine'],
        orElse: () => LiteAudioEngine.androidManaged,
      ),
      eq: LiteEqualizerConfig.fromJson(map['eq']),
      graphicEq: _gains(
        (map['graphicEq'] as List<Object?>? ?? <Object?>[]).map(_db).toList(),
      ),
      compressor: LiteCompressorConfig.fromJson(map['compressor']),
      limiter: LiteLimiterConfig.fromJson(map['limiter']),
      fx: LiteFxConfig.fromJson(map['fx']),
      convolver: LiteConvolverConfig.fromJson(map['convolver']),
      extendedVolume: _clamp(_db(map['extendedVolume']), 1, 2),
      antlClip: map['antiClip'] == true,
      fade: LiteFadeConfig.fromJson(map['fade']),
      uac2: LiteUac2Settings.fromJson(map['uac2']),
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteAudioConfig &&
      other.engine == engine &&
      other.eq == eq &&
      other.graphicEq.length == graphicEq.length &&
      other.compressor == compressor &&
      other.limiter == limiter &&
      other.fx == fx &&
      other.convolver == convolver &&
      other.extendedVolume == extendedVolume &&
      other.antlClip == antlClip &&
      other.fade == fade &&
      other.uac2 == uac2 &&
      other.graphicEq.asMap().entries.every(
        (MapEntry<int, double> entry) => entry.value == graphicEq[entry.key],
      );

  @override
  int get hashCode => Object.hash(
    engine,
    eq,
    Object.hashAll(graphicEq),
    compressor,
    limiter,
    fx,
    convolver,
    extendedVolume,
    antlClip,
    fade,
    uac2,
  );
}

class LiteUac2Device {
  const LiteUac2Device({
    required this.id,
    this.name = '',
    this.manufacturer = '',
    this.productName = '',
    this.serial = '',
    this.vendorId = 0,
    this.productId = 0,
    this.sampleRates = const <int>[],
    this.bitDepths = const <int>[],
    this.channels = 2,
    this.volumeFraction,
    this.active = false,
  });

  final String id;
  final String name;
  final String manufacturer;
  final String productName;
  final String serial;
  final int vendorId;
  final int productId;
  final List<int> sampleRates;
  final List<int> bitDepths;
  final int channels;
  final double? volumeFraction;
  final bool active;

  factory LiteUac2Device.fromMap(Object? value) {
    if (value is LiteUac2Device) return value;
    final Map<String, Object?> map = _map(value);
    return LiteUac2Device(
      id: _text(map['id']),
      name: _text(map['name']),
      manufacturer: _text(map['manufacturer']),
      productName: _text(map['productName']),
      serial: _text(map['serial']),
      vendorId: _int(map['vendorId'], 0),
      productId: _int(map['productId'], 0),
      sampleRates: _ints(map['sampleRates']),
      bitDepths: _ints(map['bitDepths']),
      channels: _int(map['channels'], 2).clamp(1, 32),
      volumeFraction: _optionalFraction(map['volumeFraction']),
      active: map['active'] == true,
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteUac2Device &&
      other.id == id &&
      other.name == name &&
      other.manufacturer == manufacturer &&
      other.productName == productName &&
      other.serial == serial &&
      other.vendorId == vendorId &&
      other.productId == productId &&
      other.sampleRates.length == sampleRates.length &&
      other.bitDepths.length == bitDepths.length &&
      other.channels == channels &&
      other.volumeFraction == volumeFraction &&
      other.active == active &&
      other.sampleRates.asMap().entries.every(
        (MapEntry<int, int> entry) => entry.value == sampleRates[entry.key],
      ) &&
      other.bitDepths.asMap().entries.every(
        (MapEntry<int, int> entry) => entry.value == bitDepths[entry.key],
      );

  @override
  int get hashCode => Object.hash(
    id,
    name,
    manufacturer,
    productName,
    serial,
    vendorId,
    productId,
    Object.hashAll(sampleRates),
    Object.hashAll(bitDepths),
    channels,
    volumeFraction,
    active,
  );
}

class LiteUac2Status {
  const LiteUac2Status({
    this.deviceId = '',
    this.connected = false,
    this.active = false,
    this.error = '',
  });

  static const LiteUac2Status disconnected = LiteUac2Status();

  final String deviceId;
  final bool connected;
  final bool active;
  final String error;

  factory LiteUac2Status.fromMap(Object? value) {
    final Map<String, Object?> map = _map(value);
    return LiteUac2Status(
      deviceId: _text(map['deviceId']),
      connected: map['connected'] == true,
      active: map['active'] == true,
      error: _text(map['error']),
    );
  }

  @override
  bool operator ==(Object other) =>
      other is LiteUac2Status &&
      other.deviceId == deviceId &&
      other.connected == connected &&
      other.active == active &&
      other.error == error;

  @override
  int get hashCode => Object.hash(deviceId, connected, active, error);
}

double _db(Object? value) => value is num ? value.toDouble() : 0;

double _clamp(double value, double min, double max) =>
    value.clamp(min, max).toDouble();

double _gain(double value) => _clamp(value, -12, 12);

double _preamp(double value) => _clamp(value, -24, 12);

List<double> _gains(List<double> values) => <double>[
  for (final double value in values) _gain(value),
];

int _int(Object? value, int fallback) =>
    value is num ? value.toInt() : fallback;

double? _optionalFraction(Object? value) =>
    value is num ? _clamp(value.toDouble(), 0, 1) : null;

List<int> _ints(Object? value) => <int>[
  if (value is List)
    for (final Object? item in value)
      if (item is num) item.toInt(),
];

String _text(Object? value) => value is String ? value : '';

Map<String, Object?> _map(Object? value) =>
    value is Map
        ? <String, Object?>{
          for (final MapEntry<Object?, Object?> entry in value.entries)
            if (entry.key is String) entry.key! as String: entry.value,
        }
        : <String, Object?>{};
