// [file] lite_image_fade.dart - 区块索引: [fade]
import 'package:flutter/widgets.dart';

// [fade] 图片出现时的淡入时长。
const Duration liteImageFadeDuration = Duration(milliseconds: 200);

// [fade] 单图场景的 `Image.frameBuilder`：首帧到达后 200ms 淡入。
//
// 封面不走这里：它要先垫住占位块再淡入，逻辑在 `lite_media_row.dart` 的
// `_CoverState` 里（用 AnimationController 才能覆盖「同步命中缓存」的情形）。
ImageFrameBuilder liteImageFadeBuilder() =>
    (
      BuildContext context,
      Widget child,
      int? frame,
      bool wasSynchronouslyLoaded,
    ) => wasSynchronouslyLoaded
    ? child
    : AnimatedOpacity(
        opacity: frame == null ? 0 : 1,
        duration: liteImageFadeDuration,
        curve: Curves.easeOut,
        child: child,
      );
