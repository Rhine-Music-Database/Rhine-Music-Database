import 'package:clarity_flutter/clarity_flutter.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';

void main() {
  testWidgets('a provider cover URL is rendered when no cache is available', (
    tester,
  ) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: const Center(
          child: LiteCover(
            cover: 'https://example.test/cover.jpg',
            artCache: null,
            glyph: LiteGlyph.album,
          ),
        ),
      ),
    );
    await tester.pump();

    final Image image = tester.widget<Image>(find.byType(Image));
    final ImageProvider<Object> provider = image.image;
    expect(
      provider is ResizeImage ? provider.imageProvider : provider,
      isA<NetworkImage>(),
    );
    expect(image.filterQuality, FilterQuality.low);
    expect(find.byType(LiteIcon), findsNothing);
    expect(find.byType(ClarityMask), findsOneWidget);
  });
}
