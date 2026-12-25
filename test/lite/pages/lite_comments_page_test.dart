import 'package:flutter/foundation.dart' show ValueListenable;
import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/domain/comments/comment_controller.dart';
import 'package:rhine_music_database/lite/pages/lite_comments_page.dart';
import 'package:rhine_music_database/provider/provider_gateway.dart';

const SirenSong _song = SirenSong(
  id: 'track-a',
  title: '曲目甲',
  artist: '歌手',
  album: '',
  albumId: '',
  cover: '',
  sourceUrl: '',
  lyricUrl: '',
  durationMs: 90000,
);

class _FakeGateway implements ProviderGateway {
  @override
  String get providerId => 'comments-fixture';

  @override
  bool capability(String key, {bool fallback = true}) => key == 'comments';

  @override
  Future<ProviderCommentPage> comments({
    required String trackId,
    required ProviderCommentSort sort,
    required int page,
    String cursor = '',
  }) async => const ProviderCommentPage(
    comments: <ProviderComment>[
      ProviderComment(
        id: 'c1',
        content: '这首循环了一整天。',
        nickname: '乐迷甲',
        timeLabel: '3天前',
        likedCount: 12,
        replyCount: 2,
        inlineReplies: <ProviderComment>[
          ProviderComment(
            id: 'c1-r0',
            content: '同感。',
            nickname: '乐迷乙',
            timeLabel: '2天前',
          ),
        ],
        inlineMore: true,
      ),
    ],
    totalCount: 1,
  );

  @override
  Future<ProviderRepliesPage> replies({
    required String commentId,
    required int page,
  }) async => const ProviderRepliesPage(
    comments: <ProviderComment>[
      ProviderComment(
        id: 'c1-r1',
        content: '我也在循环。',
        nickname: '路人丙',
        timeLabel: '1天前',
        replyTo: '乐迷乙',
      ),
    ],
  );

  @override
  dynamic noSuchMethod(Invocation invocation) => super.noSuchMethod(invocation);
}

Widget _page(CommentController comments, ValueListenable<int> revision) =>
    MaterialApp(
      home: Scaffold(
        body: LiteCommentsPage(
          comments: comments,
          rebuild: revision,
          song: _song,
        ),
      ),
    );

void main() {
  testWidgets('评论列表渲染头像占位、内联回复与回复昵称前缀', (tester) async {
    final ValueNotifier<int> revision = ValueNotifier<int>(0);
    addTearDown(revision.dispose);
    final CommentController comments = CommentController(
      gateway: _FakeGateway(),
      onChanged: () => revision.value++,
    );
    addTearDown(comments.close);
    await comments.load(trackId: _song.id, trackLabel: _song.title);

    await tester.pumpWidget(_page(comments, revision));

    // 标题 caption 带总数；正文、昵称、时间齐备。
    expect(find.text('COMMENTS / 01'), findsOneWidget);
    expect(find.text('这首循环了一整天。'), findsOneWidget);
    expect(find.text('乐迷甲'), findsOneWidget);
    expect(find.text('3天前'), findsOneWidget);
    expect(find.text('♥ 12'), findsOneWidget);
    // 无头像 URL：回退昵称首字圆形占位。
    expect(find.text('乐'), findsOneWidget);
    // 未展开回复：显示内联预览行（无 replyTo 前缀）。
    expect(find.text('乐迷乙：同感。'), findsOneWidget);
  });

  testWidgets('展开回复显示全量页且被回复者前缀生效', (tester) async {
    final ValueNotifier<int> revision = ValueNotifier<int>(0);
    addTearDown(revision.dispose);
    final CommentController comments = CommentController(
      gateway: _FakeGateway(),
      onChanged: () => revision.value++,
    );
    addTearDown(comments.close);
    await comments.load(trackId: _song.id, trackLabel: _song.title);

    await tester.pumpWidget(_page(comments, revision));

    await tester.tap(find.text('回复 1'));
    await tester.pumpAndSettle();
    // 展开态换全量回复页：内联预览消失，回复行带被回复者前缀。
    expect(find.text('乐迷乙：同感。'), findsNothing);
    expect(find.text('收起回复'), findsOneWidget);
    expect(find.text('路人丙：回复 @乐迷乙：我也在循环。'), findsOneWidget);

    // 收起后回到内联预览。
    await tester.tap(find.text('收起回复'));
    await tester.pumpAndSettle();
    expect(find.text('乐迷乙：同感。'), findsOneWidget);
    expect(find.text('路人丙：回复 @乐迷乙：我也在循环。'), findsNothing);
  });
}
