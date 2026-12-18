import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/core/mode/mode_store.dart';
import 'package:rhine_music_database/entry/entry_app.dart';
import 'package:rhine_music_database/entry/platform_entry.dart';

class _Store implements ModeStore {
  _Store(this.selection);

  ModeSelection selection;
  final List<RhineMode> writes = <RhineMode>[];

  @override
  Future<ModeSelection> read() async => selection;

  @override
  Future<void> write(RhineMode mode) async {
    writes.add(mode);
    selection = switch (mode) {
      RhineMode.full => ModeSelection.full,
      RhineMode.lite => ModeSelection.lite,
    };
  }
}

Widget _stub(String label) => MaterialApp(home: Text(label));

void main() {
  testWidgets('Android keeps the native mode handoff surface', (
    WidgetTester tester,
  ) async {
    debugDefaultTargetPlatformOverride = TargetPlatform.android;
    try {
      await tester.pumpWidget(const PlatformEntryApp());
      await tester.pump();
      expect(find.byType(EntryApp), findsOneWidget);
    } finally {
      debugDefaultTargetPlatformOverride = null;
    }
  });

  testWidgets('Linux runs the chosen Full app in-process', (
    WidgetTester tester,
  ) async {
    debugDefaultTargetPlatformOverride = TargetPlatform.linux;
    try {
      final _Store store = _Store(ModeSelection.missing);
      await tester.pumpWidget(
        PlatformEntryApp(
          linuxStore: store,
          fullBuilder: (_) => _stub('FULL'),
          liteBuilder: (_) => _stub('LITE'),
        ),
      );
      await tester.pump();
      expect(find.text('选择使用模式'), findsOneWidget);

      await tester.tap(find.byKey(const Key('entry-full')));
      await tester.pumpAndSettle();

      expect(store.writes, <RhineMode>[RhineMode.full]);
      expect(find.text('FULL'), findsOneWidget);
    } finally {
      debugDefaultTargetPlatformOverride = null;
    }
  });

  testWidgets('Linux restores a stored Lite selection without prompting', (
    WidgetTester tester,
  ) async {
    debugDefaultTargetPlatformOverride = TargetPlatform.linux;
    try {
      final _Store store = _Store(ModeSelection.lite);
      await tester.pumpWidget(
        PlatformEntryApp(
          linuxStore: store,
          fullBuilder: (_) => _stub('FULL'),
          liteBuilder: (_) => _stub('LITE'),
        ),
      );
      await tester.pumpAndSettle();

      expect(store.writes, <RhineMode>[RhineMode.lite]);
      expect(find.text('LITE'), findsOneWidget);
      expect(find.text('选择使用模式'), findsNothing);
    } finally {
      debugDefaultTargetPlatformOverride = null;
    }
  });

  testWidgets('Linux exit crosses the host boundary', (
    WidgetTester tester,
  ) async {
    debugDefaultTargetPlatformOverride = TargetPlatform.linux;
    try {
      bool exited = false;
      await tester.pumpWidget(
        PlatformEntryApp(
          linuxStore: _Store(ModeSelection.missing),
          fullBuilder: (_) => _stub('FULL'),
          liteBuilder: (_) => _stub('LITE'),
          exitApplication: () async {
            exited = true;
          },
        ),
      );
      await tester.pump();
      await tester.tap(find.byKey(const Key('entry-exit')));
      await tester.pump();
      expect(exited, isTrue);
    } finally {
      debugDefaultTargetPlatformOverride = null;
    }
  });
}
