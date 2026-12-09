import 'dart:io';

import 'package:flutter_test/flutter_test.dart';

void main() {
  final Directory packageRoot = Directory.current;
  final Directory libRoot = Directory('${packageRoot.path}/lib');
  final RegExp directivePattern = RegExp(
    r'''\b(?:import|export)\s+([^;]+);''',
    multiLine: true,
  );
  final RegExp uriPattern = RegExp(r'''['"]([^'"]+)['"]''');

  Set<String> reachableFrom(String entry) {
    final Set<String> visited = <String>{};
    final List<File> pending = <File>[File('${libRoot.path}/$entry')];

    while (pending.isNotEmpty) {
      final File file = pending.removeLast().absolute;
      final String path = file.path;
      if (!visited.add(path) || !file.existsSync()) continue;

      final String source = file.readAsStringSync();
      for (final RegExpMatch directive in directivePattern.allMatches(source)) {
        final String clause = directive.group(1)!;
        // Conditional imports can name several local libraries. Inspect each URI;
        // package:flutter and other dependencies are outside this source boundary.
        for (final RegExpMatch match in uriPattern.allMatches(clause)) {
          final String uri = match.group(1)!;
          final File? target = _resolveLocalUri(uri, file, libRoot);
          if (target != null) pending.add(target);
        }
      }
    }

    return visited
        .map((String path) => path.replaceFirst('${packageRoot.path}/', ''))
        .toSet();
  }

  test('Lite entry does not reach Full UI, HUD, or Qt view modules', () {
    final Set<String> reachable = reachableFrom('lite/main.dart');
    final List<String> forbidden = reachable.where((String path) {
      return path == 'lib/basic/basic_app.dart' ||
          path == 'lib/basic/basic_hud.dart' ||
          path == 'lib/basic/basic_startup_view.dart' ||
          path == 'lib/basic/basic_settings_portrait.dart' ||
          path == 'lib/basic/basic_plugins_portrait.dart' ||
          path == 'lib/basic/basic_hud_resources.dart' ||
          path.startsWith('lib/hud/portrait/') ||
          path.startsWith('lib/hud/pages/') ||
          path == 'lib/basic/qt_scene_view.dart' ||
          path.startsWith('lib/scene/');
    }).toList()..sort();

    expect(forbidden, isEmpty, reason: 'Lite imports ${forbidden.join(', ')}');
    expect(reachable, contains('lib/lite/main.dart'));
  });

  test('Full entry does not reach Lite UI, root, navigation, or widgets', () {
    final Set<String> reachable = reachableFrom('main.dart');
    final List<String> forbidden =
        reachable.where((String path) => path.startsWith('lib/lite/')).toList()
          ..sort();

    expect(forbidden, isEmpty, reason: 'Full imports ${forbidden.join(', ')}');
  });

  test('shared core and data files do not import either mode UI', () {
    final List<String> offendingFiles = <String>[];
    for (final String area in <String>['core', 'data']) {
      final Directory directory = Directory('${libRoot.path}/$area');
      if (!directory.existsSync()) continue;
      for (final File file
          in directory
              .listSync(recursive: true)
              .whereType<File>()
              .where((File file) => file.path.endsWith('.dart'))) {
        final String source = file.readAsStringSync();
        final bool importsModeUi = directivePattern
            .allMatches(source)
            .expand(
              (RegExpMatch directive) =>
                  uriPattern.allMatches(directive.group(1)!),
            )
            .map((RegExpMatch match) => match.group(1)!)
            .any(
              (String uri) =>
                  uri.contains('/lite/') ||
                  uri.endsWith('/lite') ||
                  uri.contains('/basic/basic_app.dart') ||
                  uri.contains('/basic/basic_hud.dart') ||
                  uri.contains('/hud/portrait/') ||
                  uri.contains('/hud/pages/'),
            );
        if (importsModeUi) {
          offendingFiles.add(
            file.path.replaceFirst('${packageRoot.path}/', ''),
          );
        }
      }
    }

    expect(offendingFiles, isEmpty);
  });
}

File? _resolveLocalUri(String uri, File source, Directory libRoot) {
  if (uri.startsWith('package:rhine_music_database/')) {
    return File(
      '${libRoot.path}/${uri.substring('package:rhine_music_database/'.length)}',
    );
  }
  if (uri.startsWith('package:') || uri.startsWith('dart:')) return null;
  return File(Uri.file(source.parent.path).resolve(uri).toFilePath());
}
