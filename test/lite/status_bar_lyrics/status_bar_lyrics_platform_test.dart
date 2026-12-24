import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/status_bar_lyrics/status_bar_lyrics_platform.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  group('StatusBarLyricsConfig', () {
    test('defaults to black text at 100% and white mask at 0%', () {
      const StatusBarLyricsConfig config = StatusBarLyricsConfig();
      expect(config.textColor, statusBarLyricsDefaultTextColor);
      expect(config.textColor, 0x000000);
      expect(config.textOpacityPercent, 100);
      expect(config.backgroundColor, statusBarLyricsDefaultBackgroundColor);
      expect(config.backgroundColor, 0xFFFFFF);
      expect(config.backgroundOpacityPercent, 0);
      expect(config.maxY, 80);
    });

    test('parses native bounds and clamps width/font/coordinates', () {
      final StatusBarLyricsConfig config = StatusBarLyricsConfig.fromMap(
        <Object?, Object?>{
          'enabled': true,
          'permissionGranted': true,
          'x': 999,
          'y': -20,
          'widthPercent': 160,
          'fontSize': 3,
          'screenWidth': 400,
          'screenHeight': 800,
          'overlayWidth': 280,
          'overlayHeight': 28,
          'maxX': 60,
          'maxY': 772,
          'textColor': 0x123456,
          'textOpacityPercent': 150,
          'backgroundColor': 0xABCDEF,
          'backgroundOpacityPercent': -10,
        },
      );

      expect(config.enabled, isTrue);
      expect(config.permissionGranted, isTrue);
      expect(config.widthPercent, statusBarLyricsMaxWidthPercent);
      expect(config.fontSize, statusBarLyricsMinFontSize);
      expect(config.x, 60);
      expect(config.y, 0);
      expect(config.screenWidth, 400);
      expect(config.maxY, 80);
      expect(config.textColor, 0x123456);
      expect(config.textOpacityPercent, 100);
      expect(config.backgroundColor, 0xABCDEF);
      expect(config.backgroundOpacityPercent, 0);
    });

    test('width and font ranges match the native contract', () {
      final StatusBarLyricsConfig config = StatusBarLyricsConfig.fromMap(
        <Object?, Object?>{
          'widthPercent': 1,
          'fontSize': 99,
          'textColor': -1,
          'backgroundColor': 0x1000000,
        },
      );
      expect(config.minWidthPercent, statusBarLyricsMinWidthPercent);
      expect(config.maxWidthPercent, statusBarLyricsMaxWidthPercent);
      expect(config.minFontSize, statusBarLyricsMinFontSize);
      expect(config.maxFontSize, statusBarLyricsMaxFontSize);
      expect(config.widthPercent, 10);
      expect(config.fontSize, 36);
      expect(config.textColor, 0);
      expect(config.backgroundColor, 0xFFFFFF);
    });

    test('caps native maxY and y at 10 percent of screen height', () {
      final StatusBarLyricsConfig config = StatusBarLyricsConfig.fromMap(
        const <Object?, Object?>{'screenHeight': 1000, 'maxY': 900, 'y': 700},
      );
      expect(statusBarLyricsMaxYPercent, 10);
      expect(config.maxY, 100);
      expect(config.y, 100);
    });
  });

  group('statusBarLyricsErrorText', () {
    test('keeps the original platform message, code and details', () {
      final PlatformException error = PlatformException(
        code: 'permission_settings_unavailable',
        message: '无法发起悬浮窗权限申请：ActivityNotFoundException: No Activity found',
        details: <String, Object?>{
          'failures': <Object?>['package', 'generic'],
        },
      );
      final String text = statusBarLyricsErrorText(error);
      expect(text, contains('ActivityNotFoundException: No Activity found'));
      expect(text, contains('permission_settings_unavailable'));
      expect(text, contains('failures'));
    });

    test('does not collapse two distinct errors to the same fixed text', () {
      final PlatformException denied = PlatformException(
        code: 'overlay_permission_denied',
        message: '悬浮窗权限申请未通过：用户返回时仍未授予',
      );
      final PlatformException writeFailed = PlatformException(
        code: 'config_write_failed',
        message: '无法保存状态栏歌词设置（SharedPreferences.commit 未写入）',
      );
      expect(
        statusBarLyricsErrorText(denied),
        isNot(statusBarLyricsErrorText(writeFailed)),
      );
      expect(statusBarLyricsErrorText(denied), contains('用户返回时仍未授予'));
      expect(
        statusBarLyricsErrorText(writeFailed),
        contains('SharedPreferences.commit'),
      );
    });
  });

  group('MethodChannelStatusBarLyricsPort', () {
    const MethodChannel channel = MethodChannel(statusBarLyricsChannelName);
    late TestDefaultBinaryMessenger messenger;

    setUp(() {
      messenger =
          TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    });

    tearDown(() {
      messenger.setMockMethodCallHandler(channel, null);
    });

    test(
      'forwards setEnabled and preserves PlatformException verbatim',
      () async {
        final MethodChannelStatusBarLyricsPort port =
            MethodChannelStatusBarLyricsPort();
        messenger.setMockMethodCallHandler(channel, (MethodCall call) async {
          expect(call.method, 'setEnabled');
          expect(call.arguments, true);
          throw PlatformException(
            code: 'permission_settings_security',
            message: '无法发起悬浮窗权限申请：SecurityException: denied by OEM',
            details: <String, Object?>{
              'exception': 'java.lang.SecurityException',
            },
          );
        });

        await expectLater(
          port.setEnabled(true),
          throwsA(
            isA<PlatformException>()
                .having(
                  (PlatformException e) => e.code,
                  'code',
                  'permission_settings_security',
                )
                .having(
                  (PlatformException e) => e.message,
                  'message',
                  '无法发起悬浮窗权限申请：SecurityException: denied by OEM',
                )
                .having(
                  (PlatformException e) => e.details,
                  'details',
                  <String, Object?>{'exception': 'java.lang.SecurityException'},
                ),
          ),
        );
      },
    );

    test(
      'setConfig sends only supplied fields and parses returned config',
      () async {
        final MethodChannelStatusBarLyricsPort port =
            MethodChannelStatusBarLyricsPort();
        Map<Object?, Object?>? received;
        messenger.setMockMethodCallHandler(channel, (MethodCall call) async {
          expect(call.method, 'setConfig');
          received = call.arguments as Map<Object?, Object?>;
          return <String, Object?>{
            'enabled': true,
            'permissionGranted': true,
            'x': 12,
            'y': 34,
            'widthPercent': 55,
            'fontSize': 20,
            'screenWidth': 400,
            'screenHeight': 800,
            'overlayWidth': 220,
            'overlayHeight': 30,
            'maxX': 90,
            'maxY': 770,
            'textColor': 0x112233,
            'textOpacityPercent': 70,
            'backgroundColor': 0x445566,
            'backgroundOpacityPercent': 40,
          };
        });

        final StatusBarLyricsConfig result = await port.updateConfig(
          x: 12,
          widthPercent: 55,
          fontSize: 20,
          textColor: 0x112233,
          textOpacityPercent: 70,
          backgroundColor: 0x445566,
          backgroundOpacityPercent: 40,
        );

        expect(received, <String, Object?>{
          'x': 12.0,
          'widthPercent': 55,
          'fontSize': 20.0,
          'textColor': 0x112233,
          'textOpacityPercent': 70,
          'backgroundColor': 0x445566,
          'backgroundOpacityPercent': 40,
        });
        expect(result.x, 12);
        expect(result.widthPercent, 55);
        expect(result.fontSize, 20);
        expect(result.enabled, isTrue);
        expect(result.textColor, 0x112233);
        expect(result.textOpacityPercent, 70);
        expect(result.backgroundColor, 0x445566);
        expect(result.backgroundOpacityPercent, 40);
      },
    );

    test('updateLyrics and openSettings use the shared channel', () async {
      final MethodChannelStatusBarLyricsPort port =
          MethodChannelStatusBarLyricsPort();
      final List<String> calls = <String>[];
      Map<Object?, Object?>? lyrics;
      messenger.setMockMethodCallHandler(channel, (MethodCall call) async {
        calls.add(call.method);
        if (call.method == 'updateLyrics') {
          lyrics = call.arguments as Map<Object?, Object?>;
        }
        return true;
      });

      await port.updateLyrics('原文', 'translation', playing: true);
      await port.openSettings();

      expect(calls, <String>['updateLyrics', 'openSettings']);
      expect(lyrics, <String, Object?>{
        'primary': '原文',
        'secondary': 'translation',
        'playing': true,
      });
    });

    test('invalid native response becomes a typed PlatformException', () async {
      final MethodChannelStatusBarLyricsPort port =
          MethodChannelStatusBarLyricsPort();
      messenger.setMockMethodCallHandler(channel, (MethodCall call) async {
        return 'not-a-map';
      });

      await expectLater(
        port.readConfig(),
        throwsA(
          isA<PlatformException>()
              .having(
                (PlatformException e) => e.code,
                'code',
                'invalid_response',
              )
              .having(
                (PlatformException e) => e.message,
                'message',
                contains('getConfig'),
              ),
        ),
      );
    });
  });
}
