// 展开式入场（播放条 → 曲目详情）的飞行机制回归：
// 窗口从捕获的连面块起步、共享元素副本从条子矩形飞往页面落点、交接窗口
// 副本淡出/真身淡入、结束后与普通详情形态一致；显示缩放视口下坐标换算
// 必须走完整变换（只平移会按缩放系数错位）。
import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/widgets/lite_detail_flight.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';

const SirenSong _song = SirenSong(
  id: 'flight-track',
  title: '标题文本',
  artist: '艺术家文本',
  album: '',
  albumId: '',
  cover: '',
  sourceUrl: '',
  lyricUrl: '',
  durationMs: 120000,
);

// 测试面 800×600；捕获的播放条矩形（全局坐标）与三枚共享元素矩形。
const Rect _kPanel = Rect.fromLTWH(0, 520, 800, 40);
const Rect _kCover = Rect.fromLTWH(20, 528, 38, 38);
const Rect _kTitle = Rect.fromLTWH(70, 530, 120, 16);
const Rect _kArtist = Rect.fromLTWH(70, 548, 90, 10);

/// 按全程比例推进动画（采样点不硬编码毫秒，改时长时测试自动跟随）。
Future<void> _pumpAt(WidgetTester tester, double fraction) =>
    tester.pump(kLiteFlightDuration * fraction);

Widget _harness(Widget child) {
  return MaterialApp(
    theme: LitePalette.light.theme(Brightness.light),
    home: Scaffold(
      body: Stack(
        fit: StackFit.expand,
        children: <Widget>[
          // 模拟当前 tab 页：飞行窗口外应该透出它。
          const ColoredBox(color: Color(0xff00ff00)),
          child,
        ],
      ),
    ),
  );
}

void main() {
  testWidgets(
    'flight starts at the captured bar rects and lands on page targets',
    (tester) async {
      final LiteSongFlightKeys keys = LiteSongFlightKeys();
      final LiteDetailFlight flight = LiteDetailFlight(
        source: const LiteFlightSource(
          panel: _kPanel,
          cover: _kCover,
          title: _kTitle,
          artist: _kArtist,
          song: _song,
        ),
        flightKeys: keys,
        child: Column(
          children: <Widget>[
            const SizedBox(height: 40),
            LiteFlightFade(
              child: SizedBox(key: keys.cover, width: 100, height: 100),
            ),
            LiteFlightFade(
              child: Text(
                key: keys.title,
                '标题文本',
                textAlign: TextAlign.center,
                style: const TextStyle(
                  fontSize: 24,
                  fontWeight: FontWeight.w600,
                ),
              ),
            ),
            LiteFlightFade(
              child: Text(
                key: keys.artist,
                '艺术家文本',
                style: const TextStyle(fontSize: 11),
              ),
            ),
            const Text('普通页面内容'),
          ],
        ),
      );

      await tester.pumpWidget(_harness(flight));
      // 首帧只是挂载；postFrame 实测落点并启动动画。
      await tester.pump(const Duration(milliseconds: 16));

      // 飞行起步：三枚副本在场（真身藏在 flight 下，文本同名 ×2），
      // 封面副本从条子上的 38px 方块起步。
      expect(find.byType(LiteCover), findsOneWidget);
      expect(find.text('标题文本'), findsNWidgets(2));
      expect(find.text('艺术家文本'), findsNWidgets(2));
      final Rect coverStart = tester.getRect(find.byType(LiteCover));
      expect(coverStart.left, closeTo(_kCover.left, 24));
      expect(coverStart.top, closeTo(_kCover.top, 24));
      expect(coverStart.width, closeTo(_kCover.width, 24));

      // 页面真身在交接窗口前是藏着的（LiteFlightFade → Opacity 0）。
      final Opacity pageCoverFade = tester.widget<Opacity>(
        find
            .ancestor(
              of: find.byKey(keys.cover),
              matching: find.byType(Opacity),
            )
            .first,
      );
      expect(pageCoverFade.opacity, 0);

      // [duplicate] 副本的可见度必须跟着表面渐实走：t=0 时副本与播放条上的
      // 封面/标题完全重合，若首帧就满不透明，两份同样的字叠在一起（各自
      // 图层、各自亚像素相位），抗锯齿边缘被画两遍 → 观感「共享元素变粗」。
      // 首帧必须接近透明，让条子自己的那份是唯一一份。
      double copyFade() => tester
          .widget<Opacity>(
            find
                .ancestor(
                  of: find.byType(LiteCover),
                  matching: find.byType(Opacity),
                )
                .first,
          )
          .opacity;
      expect(copyFade(), lessThan(0.15));

      // [transition] 点击首帧表面必须接近全透明：底下是磨砂模糊面 + 底栏，
      // 若首帧就盖上不透明色，观感是「点击瞬间模糊和底栏一刀切消失」。
      // 渐实走独立的 200ms 真实时间窗口（线性进度驱动，不随主曲线/总时长漂移）。
      double surfaceFade() => tester
          .widget<Opacity>(find.byKey(const ValueKey<String>('flight-surface')))
          .opacity;
      double pageFade() => tester
          .widget<Opacity>(find.byKey(const ValueKey<String>('flight-page')))
          .opacity;
      expect(surfaceFade(), lessThan(0.15));
      expect(pageFade(), lessThan(0.15));

      // 累计 ~100ms（全程的 1/10）：渐实恰好走到一半附近，仍在过渡中。
      await tester.pump(const Duration(milliseconds: 84));
      expect(surfaceFade(), inExclusiveRange(0.2, 0.9));
      // 副本与表面同步渐实：过渡中两边都只画一半，不会出现「两份满不透明
      // 的字叠在一起被画粗」。
      expect(copyFade(), inExclusiveRange(0.2, 0.9));
      // 非共享内容不能在动画开局就出现；它要等表面扩张到中段后再渐入。
      expect(pageFade(), lessThan(0.15));
      expect(find.text('普通页面内容'), findsOneWidget);

      // 动画必须真的在推进（防「端点对、过程静止」回归）：中途封面副本
      // 已显著离开条子矩形（向上飞）且尺寸放大。采样点取全程中点——对称
      // S 曲线在 0.5 处必然走完 50%，与具体曲线形状无关。
      await _pumpAt(tester, 0.5);
      final Rect coverMid = tester.getRect(find.byType(LiteCover));
      expect(coverMid.top, lessThan(_kCover.top - 100));
      expect(coverMid.width, greaterThan(50));
      // 200ms 的渐实窗口早已走完：表面是完全实体的纸底，副本也不再打折。
      expect(surfaceFade(), 1);
      expect(copyFade(), 1);
      // 到共享元素仍在返程的动画中段，非共享内容已经可见，而不是一直
      // 藏到动画结束。
      expect(pageFade(), greaterThan(0.1));

      await tester.pumpAndSettle();
      expect(surfaceFade(), 1);

      // 落地：真身现身、封面落在页面布局的实测矩形上（Column 顶对齐 +
      // 水平居中：y=40 起 100px 方块）。
      //
      // [keep] 副本**不撤场**（以前落地即卸载）：留着是为了返回动画直接拿
      // 现成的那一帧倒放——卸载再挂会重新解析路径/解码封面，按返回键的
      // 那一瞬就会闪一下。落地时它的可见度乘积正好是 0（完全不绘制），
      // 所以真身照旧是唯一可见的一份。
      expect(copyFade(), 0);
      expect(find.text('标题文本'), findsNWidgets(2));
      expect(find.text('艺术家文本'), findsNWidgets(2));
      expect(
        tester.getRect(find.byKey(keys.cover)),
        const Rect.fromLTWH(350, 40, 100, 100),
      );
      final Opacity revealed = tester.widget<Opacity>(
        find
            .ancestor(
              of: find.byKey(keys.cover),
              matching: find.byType(Opacity),
            )
            .first,
      );
      expect(revealed.opacity, 1);
    },
  );

  testWidgets(
    // [flight] 显示缩放视口（LiteDisplayScaleViewport 的整树 Transform.scale，
    // 设置里可调 ≠100%）：捕获矩形是乘过缩放的全局坐标，换算必须走完整
    // 逆变换——只平移会让副本整体按缩放系数错位（交接闪现的根源）。
    'scaled viewport keeps copies aligned with bar rects and page targets',
    (tester) async {
      const double kScale = 1.25;
      // 播放条矩形：逻辑值 ×缩放 = 全局捕获值（与真机同构）。
      Rect scaled(Rect r) => Rect.fromLTWH(
        r.left * kScale,
        r.top * kScale,
        r.width * kScale,
        r.height * kScale,
      );
      const Rect kCover = Rect.fromLTWH(20, 448, 38, 38);
      const Rect kTitle = Rect.fromLTWH(70, 450, 120, 16);
      const Rect kArtist = Rect.fromLTWH(70, 468, 90, 10);
      final LiteSongFlightKeys keys = LiteSongFlightKeys();
      final LiteDetailFlight flight = LiteDetailFlight(
        source: LiteFlightSource(
          panel: const Rect.fromLTWH(0, 440, 640, 40),
          cover: scaled(kCover),
          title: scaled(kTitle),
          artist: scaled(kArtist),
          song: _song,
        ),
        flightKeys: keys,
        child: Column(
          children: <Widget>[
            const SizedBox(height: 40),
            SizedBox(key: keys.cover, width: 100, height: 100),
            Text(key: keys.title, '标题文本'),
            Text(key: keys.artist, '艺术家文本'),
          ],
        ),
      );

      // 复刻 LiteDisplayScaleViewport 结构：外层 800×600 固定面，
      // OverflowBox 放行更小的逻辑视口（640×480），Transform.scale 1.25
      // 从左上角放大回铺满——Transform 只影响绘制不改布局约束，没有
      // OverflowBox 的话 StackFit.expand 会把 800×600 硬塞给内容。
      await tester.pumpWidget(
        MaterialApp(
          theme: LitePalette.light.theme(Brightness.light),
          home: Scaffold(
            body: SizedBox(
              width: 800,
              height: 600,
              child: OverflowBox(
                alignment: Alignment.topLeft,
                minWidth: 0,
                maxWidth: double.infinity,
                minHeight: 0,
                maxHeight: double.infinity,
                child: MediaQuery(
                  data: const MediaQueryData(size: Size(640, 480)),
                  child: Transform.scale(
                    scale: kScale,
                    alignment: Alignment.topLeft,
                    child: SizedBox(
                      width: 640,
                      height: 480,
                      child: Stack(
                        fit: StackFit.expand,
                        children: <Widget>[
                          const ColoredBox(color: Color(0xff00ff00)),
                          flight,
                        ],
                      ),
                    ),
                  ),
                ),
              ),
            ),
          ),
        ),
      );
      await tester.pump(const Duration(milliseconds: 16));
      await tester.pumpAndSettle();

      // 落地：逻辑布局 640×480（封面 100px 居中 → 逻辑 (270,40)），
      // 全局坐标 ×1.25。
      expect(
        tester.getRect(find.byKey(keys.cover)),
        Rect.fromLTWH(
          (640 - 100) / 2 * kScale,
          40 * kScale,
          100 * kScale,
          100 * kScale,
        ),
      );
    },
  );

  testWidgets(
    'interrupted entry reverses from the current progress to the bar rects',
    (tester) async {
      final ValueNotifier<int> epoch = ValueNotifier<int>(0);
      addTearDown(epoch.dispose);
      int closedCount = 0;
      final LiteSongFlightKeys keys = LiteSongFlightKeys();
      final LiteDetailFlight flight = LiteDetailFlight(
        source: const LiteFlightSource(
          panel: _kPanel,
          cover: _kCover,
          title: _kTitle,
          artist: _kArtist,
          song: _song,
        ),
        flightKeys: keys,
        closeEpoch: epoch,
        onClosed: () => closedCount++,
        child: Column(
          children: <Widget>[
            const SizedBox(height: 40),
            SizedBox(key: keys.cover, width: 100, height: 100),
            Text(key: keys.title, '标题文本'),
            Text(key: keys.artist, '艺术家文本'),
          ],
        ),
      );

      await tester.pumpWidget(_harness(flight));
      await tester.pump(const Duration(milliseconds: 16));
      // 入场中段（47% 处副本已明确离开条子、仍在途中）。
      await _pumpAt(tester, 0.47);
      // 入场中：副本已离开条子、尚未到落点。
      final Rect midRect = tester.getRect(find.byType(LiteCover));
      expect(midRect.top, lessThan(_kCover.top - 50));
      expect(midRect.top, greaterThan(90));

      // 打断：back() 命中 flight → 关闭纪元递增 → 从当前进度反向倒放。
      epoch.value++;
      await tester.pumpAndSettle();

      // 退场完成：回调恰一次；t=0 渲染（表面塌回连面块、副本回到条子矩形）
      // 保持到摘层——本测试不摘层，正好验证最终帧与入场起点重合。
      expect(closedCount, 1);
      final Rect backRect = tester.getRect(find.byType(LiteCover));
      expect(backRect.top, closeTo(_kCover.top, 24));
      expect(backRect.left, closeTo(_kCover.left, 24));
      // 页面真身重新藏起（reveal 回到 0）。
      final Opacity pageCoverFade = tester.widget<Opacity>(
        find
            .ancestor(
              of: find.byKey(keys.cover),
              matching: find.byType(Opacity),
            )
            .first,
      );
      expect(pageCoverFade.opacity, 0);
    },
  );

  // [seed] 封面副本不重新加载：它拿播放条**当前上屏的那张图**当垫图——
  // 同一个文件 + 同一个 cacheWidth = 同一个 ImageProvider 键，图像缓存里
  // 已经解码好的那一帧可以直接用，副本首帧就有图（不再「占位块闪一下」）。
  testWidgets('cover copy seeds from the bar frame instead of reloading', (
    tester,
  ) async {
    final LiteSongFlightKeys keys = LiteSongFlightKeys();
    final LiteDetailFlight flight = LiteDetailFlight(
      source: const LiteFlightSource(
        panel: _kPanel,
        cover: _kCover,
        title: _kTitle,
        artist: _kArtist,
        song: _song,
        coverPath: '/tmp/lite-bar-cover.img',
      ),
      flightKeys: keys,
      child: Column(
        children: <Widget>[
          const SizedBox(height: 40),
          SizedBox(key: keys.cover, width: 100, height: 100),
          Text(key: keys.title, '标题文本'),
          Text(key: keys.artist, '艺术家文本'),
        ],
      ),
    );

    await tester.pumpWidget(_harness(flight));
    await tester.pump(const Duration(milliseconds: 16));

    final Image seed = tester.widget<Image>(
      find.descendant(of: find.byType(LiteCover), matching: find.byType(Image)),
    );
    final ResizeImage provider = seed.image as ResizeImage;
    // 键必须与播放条封面逐字一致：同文件、cacheWidth = ceil(38 × dpr)。
    expect(
      provider.width,
      (kLiteBarCoverSize * tester.view.devicePixelRatio).ceil(),
    );
    expect(
      (provider.imageProvider as FileImage).file.path,
      '/tmp/lite-bar-cover.img',
    );
    await tester.pumpAndSettle();
  });

  testWidgets(
    'close request after settle also reverses back to the bar rects',
    (tester) async {
      final ValueNotifier<int> epoch = ValueNotifier<int>(0);
      addTearDown(epoch.dispose);
      int closedCount = 0;
      final LiteSongFlightKeys keys = LiteSongFlightKeys();
      final LiteDetailFlight flight = LiteDetailFlight(
        source: const LiteFlightSource(
          panel: _kPanel,
          cover: _kCover,
          title: _kTitle,
          artist: _kArtist,
          song: _song,
        ),
        flightKeys: keys,
        closeEpoch: epoch,
        onClosed: () => closedCount++,
        child: Column(
          children: <Widget>[
            const SizedBox(height: 40),
            SizedBox(key: keys.cover, width: 100, height: 100),
            Text(key: keys.title, '标题文本'),
          ],
        ),
      );

      await tester.pumpWidget(_harness(flight));
      await tester.pump(const Duration(milliseconds: 16));
      await tester.pumpAndSettle();
      // 落定态：副本常驻但不绘制（可见度 0），页面真身是唯一可见的一份。
      expect(
        tester
            .widget<Opacity>(
              find
                  .ancestor(
                    of: find.byType(LiteCover),
                    matching: find.byType(Opacity),
                  )
                  .first,
            )
            .opacity,
        0,
      );

      epoch.value++;
      await tester.pumpAndSettle();
      expect(closedCount, 1);
      // 倒放后副本回到条子矩形（页面真身同步退场）；因为落定期间它一直
      // 在场，这一趟不需要重新加载封面。
      final Rect backRect = tester.getRect(find.byType(LiteCover));
      expect(backRect.top, closeTo(_kCover.top, 24));
      expect(backRect.width, closeTo(_kCover.width, 24));
    },
  );

  // [stale] 详情开着时切了歌：退场前按当前播放曲目重新捕获条子现状，
  // 退场副本改飞当前这首（内容与起点矩形一起换）——否则副本带着打开时
  // 那份旧封面飞回已显示新曲目的条子上，返回瞬间闪旧封面。共享元素动画
  // 始终保留，不因切歌而缺席。
  testWidgets('close after a track change flies the live song back to the bar', (
    tester,
  ) async {
    const SirenSong next = SirenSong(
      id: 'flight-track-b',
      title: '换曲后的标题',
      artist: '换曲后的艺术家',
      album: '',
      albumId: '',
      cover: '',
      sourceUrl: '',
      lyricUrl: '',
      durationMs: 120000,
    );
    const LiteFlightSource recaptured = LiteFlightSource(
      panel: _kPanel,
      cover: _kCover,
      title: _kTitle,
      artist: _kArtist,
      song: next,
    );
    final ValueNotifier<int> epoch = ValueNotifier<int>(0);
    addTearDown(epoch.dispose);
    int closedCount = 0;
    final LiteSongFlightKeys keys = LiteSongFlightKeys();
    final LiteDetailFlight flight = LiteDetailFlight(
      source: const LiteFlightSource(
        panel: _kPanel,
        cover: _kCover,
        title: _kTitle,
        artist: _kArtist,
        song: _song,
      ),
      flightKeys: keys,
      // 详情开着时条子已换成 next：退场回调返回重新捕获的现状。
      liveSource: () => recaptured,
      closeEpoch: epoch,
      onClosed: () => closedCount++,
      child: Column(
        children: <Widget>[
          const SizedBox(height: 40),
          SizedBox(key: keys.cover, width: 100, height: 100),
          Text(key: keys.title, '换曲后的标题'),
          Text(key: keys.artist, '换曲后的艺术家'),
        ],
      ),
    );

    await tester.pumpWidget(_harness(flight));
    await tester.pump(const Duration(milliseconds: 16));
    await tester.pumpAndSettle();

    epoch.value++;
    await tester.pumpAndSettle();

    // 退场完成：副本回到条子矩形（动画保留），内容换成当前这首——
    // 旧标题/旧艺术家不再出现，返回瞬间不会闪打开时的那份。
    expect(closedCount, 1);
    final Rect backRect = tester.getRect(find.byType(LiteCover));
    expect(backRect.top, closeTo(_kCover.top, 24));
    expect(backRect.left, closeTo(_kCover.left, 24));
    expect(find.text('换曲后的标题'), findsNWidgets(2));
    expect(find.text('换曲后的艺术家'), findsNWidgets(2));
    expect(find.text('标题文本'), findsNothing);
    expect(find.text('艺术家文本'), findsNothing);
  });

  testWidgets(
    'missing artist row falls back gracefully (copy lands in place)',
    (tester) async {
      final LiteSongFlightKeys keys = LiteSongFlightKeys();
      final LiteDetailFlight flight = LiteDetailFlight(
        source: const LiteFlightSource(
          panel: _kPanel,
          cover: _kCover,
          title: _kTitle,
          artist: _kArtist,
          song: _song,
        ),
        flightKeys: keys,
        // 页面没有挂 artist 钥匙的组件（模拟无艺术家-专辑行的歌）。
        child: Column(
          children: <Widget>[
            const SizedBox(height: 40),
            SizedBox(key: keys.cover, width: 100, height: 100),
            Text(key: keys.title, '标题文本'),
          ],
        ),
      );

      await tester.pumpWidget(_harness(flight));
      await tester.pump(const Duration(milliseconds: 16));
      await tester.pumpAndSettle();

      // 缺落点的元素不炸动画：页面正常呈现（副本常驻但不可见，文本 ×2）。
      expect(find.text('标题文本'), findsNWidgets(2));
      expect(
        tester.getRect(find.byKey(keys.cover)),
        const Rect.fromLTWH(350, 40, 100, 100),
      );
    },
  );

  testWidgets('page shared elements render untouched without a flight scope', (
    tester,
  ) async {
    final LiteSongFlightKeys keys = LiteSongFlightKeys();
    // LiteFlightFade 在 scope 之外（其他入口/独立使用）原样透出。
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: Column(
            children: <Widget>[
              LiteFlightFade(
                child: SizedBox(key: keys.cover, width: 50, height: 50),
              ),
            ],
          ),
        ),
      ),
    );
    expect(
      find.ancestor(of: find.byKey(keys.cover), matching: find.byType(Opacity)),
      findsNothing,
    );
    expect(
      tester.getRect(find.byKey(keys.cover)),
      const Rect.fromLTWH(0, 0, 50, 50),
    );
  });

  // [duplicate] 真身只在落定那一帧接棒（硬切，不做交叉淡入淡出）。同一条
  // 文本叠着淡入时抗锯齿边缘被画两遍：透明度各 0.5 时内部墨量 0.75 而不是
  // 0.5，整段交接窗里字会先变粗再回正（「落地/返回时闪一下」）。
  test('shared elements hand over on the landing frame only', () {
    expect(liteFlightRevealOpacity(0), 0);
    expect(liteFlightRevealOpacity(kLiteFlightHandoffFrom), 0);
    expect(liteFlightRevealOpacity(0.9), 0);
    expect(liteFlightRevealOpacity(0.999), 0);
    expect(liteFlightRevealOpacity(1), 1);
  });

  // [dismiss] 详情页下拉 = 退场（不再有下拉刷新）：拖动阶段**表面顶边 1:1
  // 跟手、共享元素副本同一进度从页面落点飞向播放条**——「跟随下滑」的
  // 核心，不存在松手后才起飞；松手过阈值沿同一条时间线收尾到 t=0 收场态，
  // 没过阈值倒回落定态。
  group('pull down to dismiss', () {
    LiteDetailFlight buildFlight({
      required LiteSongFlightKeys keys,
      required ValueNotifier<int> epoch,
      required VoidCallback onDismiss,
      required VoidCallback onClosed,
    }) {
      return LiteDetailFlight(
        source: const LiteFlightSource(
          panel: _kPanel,
          cover: _kCover,
          title: _kTitle,
          artist: _kArtist,
          song: _song,
        ),
        flightKeys: keys,
        closeEpoch: epoch,
        onClosed: onClosed,
        onDismiss: onDismiss,
        // 退场拖动是从页面自己的滚动通知里读的，所以页面必须是可滚动的
        // 真列表（详情页就是 ListView）。封面要包 Center：ListView 会把
        // 子项拉到满宽，不包的话落点矩形是整行宽，副本目标就错了。
        child: ListView(
          physics: const AlwaysScrollableScrollPhysics(
            parent: LiteScrollPhysics(),
          ),
          children: <Widget>[
            const SizedBox(height: 40),
            Center(
              child: LiteFlightFade(
                child: SizedBox(key: keys.cover, width: 100, height: 100),
              ),
            ),
            LiteFlightFade(child: Text(key: keys.title, '标题文本')),
            LiteFlightFade(child: Text(key: keys.artist, '艺术家文本')),
            const SizedBox(height: 1200),
          ],
        ),
      );
    }

    Rect surfaceOf(WidgetTester tester) =>
        tester.getRect(find.byKey(const ValueKey<String>('flight-surface')));

    double pageRevealOf(WidgetTester tester, Key key) => tester
        .widget<Opacity>(
          find
              .ancestor(of: find.byKey(key), matching: find.byType(Opacity))
              .first,
        )
        .opacity;

    testWidgets('pull down slides the whole page (no shared-element scrub)', (
      tester,
    ) async {
      final ValueNotifier<int> epoch = ValueNotifier<int>(0);
      addTearDown(epoch.dispose);
      int dismissCount = 0;
      final LiteSongFlightKeys keys = LiteSongFlightKeys();
      await tester.pumpWidget(
        _harness(
          buildFlight(
            keys: keys,
            epoch: epoch,
            onDismiss: () => dismissCount++,
            onClosed: () {},
          ),
        ),
      );
      await tester.pump(const Duration(milliseconds: 16));
      await tester.pumpAndSettle();
      // 落定：表面铺满整个图层，封面副本（隐形）在页面落点，真身可见。
      expect(surfaceOf(tester).top, closeTo(0, 1));
      expect(surfaceOf(tester).height, closeTo(600, 1));
      expect(pageRevealOf(tester, keys.cover), 1);

      // 下拉 40px：**整层平移**——表面形状不变（600 高）只是整体下移，
      // 页面真身照旧可见（不再有「共享元素跟手飞回条子」的擦进度）。
      final TestGesture gesture = await tester.startGesture(
        const Offset(400, 300),
      );
      await gesture.moveBy(const Offset(0, 40));
      await tester.pump();
      expect(surfaceOf(tester).top, closeTo(40, 2));
      expect(surfaceOf(tester).height, closeTo(600, 1));
      expect(pageRevealOf(tester, keys.cover), 1);

      // 累计 100px（> 判定线 0.16 屏高 = 96px？刚好压线，取 90px 更稳）。
      await gesture.moveBy(const Offset(0, 50));
      await tester.pump();
      expect(surfaceOf(tester).top, closeTo(90, 2));

      await gesture.up();
      await tester.pumpAndSettle();
      // 没过阈值：弹回原位，不退出。
      expect(dismissCount, 0);
      expect(surfaceOf(tester).top, closeTo(0, 1));
      expect(surfaceOf(tester).height, closeTo(600, 1));
    });

    testWidgets('releasing past the threshold slides the page out', (
      tester,
    ) async {
      final ValueNotifier<int> epoch = ValueNotifier<int>(0);
      addTearDown(epoch.dispose);
      int dismissCount = 0;
      int closedCount = 0;
      final LiteSongFlightKeys keys = LiteSongFlightKeys();
      await tester.pumpWidget(
        _harness(
          buildFlight(
            keys: keys,
            epoch: epoch,
            // 导航 back() 的效果：置 flightClosing 并递增关闭纪元。
            onDismiss: () {
              dismissCount++;
              epoch.value++;
            },
            onClosed: () => closedCount++,
          ),
        ),
      );
      await tester.pump(const Duration(milliseconds: 16));
      await tester.pumpAndSettle();

      // 拖过阈值（0.16 × 600 = 96px）：拖动阶段只是整层下移。
      final TestGesture gesture = await tester.startGesture(
        const Offset(400, 300),
      );
      await gesture.moveBy(const Offset(0, 40));
      await tester.pump();
      await gesture.moveBy(const Offset(0, 200));
      await tester.pump();
      expect(surfaceOf(tester).top, closeTo(240, 2));
      expect(surfaceOf(tester).height, closeTo(600, 1));

      await gesture.up();
      await tester.pump();
      // 滑出屏幕的过程中还不该回调（ticker 首帧只对齐时间基准，第二帧才动）。
      expect(dismissCount, 0);
      await tester.pump(const Duration(milliseconds: 20));
      await tester.pump(const Duration(milliseconds: 100));
      expect(surfaceOf(tester).top, greaterThan(240));

      await tester.pumpAndSettle();
      // 滑出完成后才通知导航，返场在屏幕外空跑，最后摘层。
      expect(dismissCount, 1);
      expect(closedCount, 1);
      expect(surfaceOf(tester).top, greaterThan(600));
    });
  });
}
