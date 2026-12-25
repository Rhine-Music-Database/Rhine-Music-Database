import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/domain/mv/mv_controller.dart';
import 'package:rhine_music_database/domain/mv/mv_track_validator.dart';
import 'package:rhine_music_database/domain/player/music_player.dart'
    show PreferencePort;
import 'package:rhine_music_database/lite/player/lite_mv_player.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';
import 'package:rhine_music_database/provider/provider_gateway.dart';

import '../lite_test_audio.dart';

const SirenSong _song = SirenSong(
  id: 'song-without-mv',
  title: '无 MV 曲目',
  artist: '',
  album: '',
  albumId: '',
  cover: '',
  sourceUrl: '',
  lyricUrl: '',
  durationMs: 0,
);

void main() {
  test(
    'a supported provider with no matching MV is not reported as unsupported',
    () async {
      final MvController mv = MvController(
        preferences: _MemoryPreferencePort(),
      );
      final ProviderGateway gateway = _SupportedMvGateway();
      await mv.attach(
        gateway,
        providerSupportsMv: true,
        providerSupportsMvVersions: false,
      );
      await mv.refresh(trackId: _song.id, force: true);

      expect(mv.supported, isTrue);
      expect(mv.state.status, isNot(mvUnsupportedStatus));
      expect(mv.state.status, contains('此歌曲没有关联 MV'));
    },
  );

  testWidgets('unsupported providers show terminal status without decoding', (
    tester,
  ) async {
    final descriptor = ProviderDescriptor.parse(<String, Object?>{
      'schemaVersion': 2,
      'id': 'fake',
      'display': <String, Object?>{'name': '测试来源'},
      'capabilities': <String, Object?>{'mv': false},
    });
    final gateway = UnavailableProviderGateway(descriptor);
    final controller = BasicController(audio: SilentLiteTestAudio());
    addTearDown(controller.dispose);
    final state = ValueNotifier<MvState>(const MvState());
    addTearDown(state.dispose);
    final mv = MvController(
      preferences: _MemoryPreferencePort(),
      onChanged: (MvState value) => state.value = value,
    );
    await mv.attach(
      gateway,
      providerSupportsMv: false,
      providerSupportsMvVersions: false,
    );
    int closed = 0;
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: LiteMvPage(
            controller: controller,
            mv: mv,
            state: state,
            song: _song,
            onClose: () => closed++,
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text(mvUnsupportedStatus), findsOneWidget);
    expect(find.text('自动查找：开启'), findsOneWidget);
    await tester.tap(find.text('自动查找：开启'));
    await tester.pump();
    expect(find.text('自动查找：关闭'), findsOneWidget);
    await tester.tap(find.byTooltip('关闭 MV'));
    expect(closed, 1);
  });
}

class _MemoryPreferencePort implements PreferencePort {
  final Map<String, String> _values = <String, String>{};

  @override
  String read(String key) => _values[key] ?? '';

  @override
  void write(String key, String value) => _values[key] = value;
}

class _SupportedMvGateway implements ProviderGateway {
  @override
  String get providerId => 'netease-fixture';

  @override
  Future<ProviderMvTrack> mv({
    required String trackId,
    required String versionId,
  }) async => const ProviderMvTrack(id: '', title: '', url: '', resolution: 0);

  @override
  dynamic noSuchMethod(Invocation invocation) => super.noSuchMethod(invocation);
}
