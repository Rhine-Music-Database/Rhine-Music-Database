// [file] lite_display_scale.dart - 区块索引: [scale] [transform]
import 'package:material_ui/material_ui.dart';

// [scale] 逻辑视口反向缩放，页面、弹窗和命中区域共用同一变换。
class LiteDisplayScaleViewport extends StatelessWidget {
  const LiteDisplayScaleViewport({
    required this.scale,
    required this.child,
    super.key,
  });

  final double scale;
  final Widget child;

  @override
  Widget build(BuildContext context) {
    final double effective = scale.clamp(0.5, 3.0).toDouble();
    final MediaQueryData media = MediaQuery.of(context);
    final Size viewport = media.size;
    final Size logicalViewport = Size(
      viewport.width / effective,
      viewport.height / effective,
    );
    EdgeInsets divide(EdgeInsets value) => EdgeInsets.fromLTRB(
      value.left / effective,
      value.top / effective,
      value.right / effective,
      value.bottom / effective,
    );
    return SizedBox(
      width: viewport.width,
      height: viewport.height,
      child: OverflowBox(
        alignment: Alignment.topLeft,
        minWidth: 0,
        maxWidth: double.infinity,
        minHeight: 0,
        maxHeight: double.infinity,
        child: MediaQuery(
          data: media.copyWith(
            size: logicalViewport,
            padding: divide(media.padding),
            viewPadding: divide(media.viewPadding),
            viewInsets: divide(media.viewInsets),
          ),
          child: Transform.scale(
            scale: effective,
            alignment: Alignment.topLeft,
            transformHitTests: true,
            child: SizedBox(
              width: logicalViewport.width,
              height: logicalViewport.height,
              child: child,
            ),
          ),
        ),
      ),
    );
  }
}
