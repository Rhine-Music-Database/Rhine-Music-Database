#include "AppleHudGlass.h"
#include "Glyphs.h"
#include "Host.h"
#include "HudGlassSurface.h"
#include "StepOtherTimings.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QJsonObject>
#include <QPainter>
#include <QWindow>
#include <QtMath>
#include <algorithm>
#include <utility>
#include <vector>
#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/QuartzCore.h>
#if defined(Q_OS_MACOS)
#import <AppKit/AppKit.h>
#elif defined(Q_OS_IOS)
#import <UIKit/UIKit.h>
#endif

#if (defined(Q_OS_MACOS) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000) || \
    (defined(Q_OS_IOS) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 260000)
#define RHINE_NATIVE_GLASS 1
#endif

#if RHINE_NATIVE_GLASS && defined(Q_OS_MACOS)
@interface RhineHudGlassOverlay : NSView
@end

@implementation RhineHudGlassOverlay
- (NSView *)hitTest:(NSPoint)point {
    (void)point;
    return nil;
}
@end
#endif

#if RHINE_NATIVE_GLASS && defined(Q_OS_IOS)
@interface RhineHudTabDelegate : NSObject <UITabBarControllerDelegate> {
  @public
    std::function<void(QString)> navigate;
}
- (void)openPlayer;
- (void)togglePlayback;
- (void)nextTrack;
- (void)openQueue;
@end

@implementation RhineHudTabDelegate
- (BOOL)tabBarController:(UITabBarController *)controller shouldSelectTab:(UITab *)tab {
    if (controller.selectedTab == tab && navigate) {
        // 同一标签仍可从 Qt 子页返回所属入口。
        navigate(QString::fromNSString(tab.identifier));
        return NO;
    }
    return YES;
}

- (void)tabBarController:(UITabBarController *)controller
            didSelectTab:(UITab *)tab
             previousTab:(UITab *)previousTab {
    Q_UNUSED(controller);
    Q_UNUSED(previousTab);
    if (navigate) {
        navigate(QString::fromNSString(tab.identifier));
    }
}
- (void)openPlayer {
    if (navigate) {
        navigate(QStringLiteral("player:detail"));
    }
}
- (void)togglePlayback {
    if (navigate) {
        navigate(QStringLiteral("player:toggle"));
    }
}
- (void)nextTrack {
    if (navigate) {
        navigate(QStringLiteral("player:next"));
    }
}
- (void)openQueue {
    if (navigate) {
        navigate(QStringLiteral("player:open"));
    }
}
@end

API_AVAILABLE(ios(26.0))
@interface RhineHudTabHost : UIView
@property(nonatomic, weak) UITabBarController *controller;
/** iPhone Duo 展开后迷你栏比系统给它的容器更宽，容器之外的触摸要由宿主直接转给它。 */
@property(nonatomic) BOOL accessoryOverflows;
@end

@implementation RhineHudTabHost
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    UIView *accessory = self.controller.bottomAccessory.contentView;
    if (self.accessoryOverflows && accessory.window && !accessory.hidden && accessory.alpha > .01) {
        const CGPoint local = [accessory convertPoint:point fromView:self];
        if ([accessory pointInside:local withEvent:event]) {
            UIView *inner = [accessory hitTest:local withEvent:event];
            if (inner) {
                return inner;
            }
        }
    }
    UIView *hit = [super hitTest:point withEvent:event];
    UITabBar *tabBar = self.controller.tabBar;
    // 底栏之外仍由下层 Qt 窗口接收触摸。
    if ((accessory && [hit isDescendantOfView:accessory]) || (tabBar && [hit isDescendantOfView:tabBar])) {
        return hit;
    }
    for (UIView *view = hit; view && view != self; view = view.superview) {
        if ([view isKindOfClass:UIControl.class]) {
            return hit;
        }
    }
    return nil;
}
@end

API_AVAILABLE(ios(26.0))
@interface RhineHudMiniPlayer : UIView {
    UIButton *_details;
    UIButton *_play;
    NSString *_playSymbol;
    UIButton *_next;
    UIButton *_queue;
    UIImageView *_artwork;
    UILabel *_title;
    UILabel *_subtitle;
    qint64 _coverKey;
}
@property(nonatomic) BOOL reducedMotion;
- (instancetype)initWithDelegate:(RhineHudTabDelegate *)delegate;
- (void)applyState:(const HudGlassTabBar &)state artwork:(const QImage &)artwork;
@end

@implementation RhineHudMiniPlayer
- (void)pressControl:(UIButton *)button {
    if (!self.reducedMotion && !UIAccessibilityIsReduceMotionEnabled()) {
        [UIView animateWithDuration:.09
                              delay:0.
                            options:UIViewAnimationOptionBeginFromCurrentState |
                                    UIViewAnimationOptionAllowUserInteraction
                         animations:^{
                           button.transform = CGAffineTransformMakeScale(1.04, 1.04);
                         }
                         completion:nil];
    }
}
- (void)releaseControl:(UIButton *)button {
    if (self.reducedMotion || UIAccessibilityIsReduceMotionEnabled()) {
        button.transform = CGAffineTransformIdentity;
        return;
    }
    [UIView animateWithDuration:.17
                          delay:0.
                        options:UIViewAnimationOptionBeginFromCurrentState |
                                UIViewAnimationOptionAllowUserInteraction
                     animations:^{
                       button.transform = CGAffineTransformIdentity;
                     }
                     completion:nil];
}
- (instancetype)initWithDelegate:(RhineHudTabDelegate *)delegate {
    self = [super initWithFrame:CGRectZero];
    if (!self) {
        return nil;
    }
    _details = [UIButton buttonWithType:UIButtonTypeSystem];
    _details.accessibilityLabel = @"打开当前歌曲播放页面";
    [_details addTarget:delegate action:@selector(openPlayer) forControlEvents:UIControlEventTouchUpInside];
    _play = [UIButton buttonWithType:UIButtonTypeSystem];
    [_play addTarget:delegate action:@selector(togglePlayback) forControlEvents:UIControlEventTouchUpInside];
    _next = [UIButton buttonWithType:UIButtonTypeSystem];
    [_next addTarget:delegate action:@selector(nextTrack) forControlEvents:UIControlEventTouchUpInside];
    [_next setImage:[UIImage systemImageNamed:@"forward.end.fill"] forState:UIControlStateNormal];
    _next.accessibilityLabel = @"下一首";
    _queue = [UIButton buttonWithType:UIButtonTypeSystem];
    [_queue addTarget:delegate action:@selector(openQueue) forControlEvents:UIControlEventTouchUpInside];
    [_queue setImage:[UIImage systemImageNamed:@"list.bullet"] forState:UIControlStateNormal];
    _queue.accessibilityLabel = @"播放队列";
    _queue.tintColor = UIColor.labelColor;
    for (UIButton *button in @[ _details, _play, _next, _queue ]) {
        [button addTarget:self
                      action:@selector(pressControl:)
            forControlEvents:UIControlEventTouchDown | UIControlEventTouchDragEnter];
        [button addTarget:self
                      action:@selector(releaseControl:)
            forControlEvents:UIControlEventTouchUpInside | UIControlEventTouchUpOutside |
                             UIControlEventTouchDragExit | UIControlEventTouchCancel];
    }
    _play.tintColor = UIColor.labelColor;
    _next.tintColor = UIColor.labelColor;

    _artwork = [[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"music.note"]];
    _artwork.contentMode = UIViewContentModeCenter;
    _artwork.preferredSymbolConfiguration =
        [UIImageSymbolConfiguration configurationWithPointSize:16. weight:UIImageSymbolWeightMedium];
    _artwork.backgroundColor = UIColor.tertiarySystemFillColor;
    _artwork.clipsToBounds = YES;
    _artwork.layer.cornerRadius = 6.;
    _artwork.tintColor = UIColor.secondaryLabelColor;
    _title = [[UILabel alloc] init];
    _title.font = [UIFont preferredFontForTextStyle:UIFontTextStyleSubheadline];
    _title.textColor = UIColor.labelColor;
    _subtitle = [[UILabel alloc] init];
    _subtitle.font = [UIFont preferredFontForTextStyle:UIFontTextStyleCaption1];
    _subtitle.textColor = UIColor.secondaryLabelColor;
    for (UILabel *label in @[_title, _subtitle]) {
        label.numberOfLines = 1;
        label.adjustsFontForContentSizeCategory = YES;
        label.lineBreakMode = NSLineBreakByTruncatingTail;
        [label setContentCompressionResistancePriority:UILayoutPriorityDefaultLow
                                               forAxis:UILayoutConstraintAxisHorizontal];
    }
    auto *labels = [[UIStackView alloc] initWithArrangedSubviews:@[_title, _subtitle]];
    labels.axis = UILayoutConstraintAxisVertical;
    auto *details = [[UIStackView alloc] initWithArrangedSubviews:@[_artwork, labels]];
    details.alignment = UIStackViewAlignmentCenter;
    details.spacing = 8.;
    details.userInteractionEnabled = NO;
    details.accessibilityElementsHidden = YES;
    details.translatesAutoresizingMaskIntoConstraints = NO;
    [_details addSubview:details];

    auto *controls = [[UIStackView alloc] initWithArrangedSubviews:@[ _details, _play, _next, _queue ]];
    controls.alignment = UIStackViewAlignmentFill;
    controls.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:controls];
    [NSLayoutConstraint activateConstraints:@[
        [controls.leadingAnchor constraintEqualToAnchor:self.leadingAnchor
                                               constant:HudGlassMiniPlayer::LeadingInset],
        [controls.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-6.],
        [controls.topAnchor constraintEqualToAnchor:self.topAnchor],
        [controls.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        [details.leadingAnchor constraintEqualToAnchor:_details.leadingAnchor],
        [details.trailingAnchor constraintEqualToAnchor:_details.trailingAnchor],
        [details.centerYAnchor constraintEqualToAnchor:_details.centerYAnchor],
        [_artwork.widthAnchor constraintEqualToConstant:HudGlassMiniPlayer::ArtworkWidth],
        [_artwork.heightAnchor constraintEqualToAnchor:_artwork.widthAnchor],
        [_play.widthAnchor constraintEqualToConstant:44.],
        [_next.widthAnchor constraintEqualToConstant:44.],
        [_queue.widthAnchor constraintEqualToConstant:44.],
    ]];
    return self;
}

- (void)applyState:(const HudGlassTabBar &)state artwork:(const QImage &)artwork {
    NSString *title = state.displayTitle().toNSString();
    NSString *subtitle = state.subtitle.toNSString();
    if (![_title.text isEqualToString:title]) {
        _title.text = title;
        _details.accessibilityValue = title;
    }
    if (![_subtitle.text isEqualToString:subtitle]) {
        _subtitle.text = subtitle;
        _subtitle.hidden = subtitle.length == 0;
    }
    if (_details.enabled != state.hasTrack) {
        _details.enabled = state.hasTrack;
        _play.enabled = state.hasTrack;
        _next.enabled = state.hasTrack;
    }
    NSString *symbol = [NSString stringWithUTF8String:state.playSymbol()];
    if (![_playSymbol isEqualToString:symbol]) {
        _playSymbol = symbol;
        [_play setImage:[UIImage systemImageNamed:symbol] forState:UIControlStateNormal];
    }
    const auto pose = state.loading ? GlassPlayPose{} : state.playPose.value_or(GlassPlayPose{});
    _play.imageView.transform = CGAffineTransformMakeScale(pose.scale, pose.scale);
    _play.imageView.alpha = pose.opacity * std::max(pose.pauseMix, 1. - pose.pauseMix);
    _play.accessibilityLabel = [NSString stringWithUTF8String:state.playLabel()];
    if (artwork.cacheKey() != _coverKey) {
        _coverKey = artwork.cacheKey();
        if (CGImageRef pixels = artwork.toCGImage()) {
            _artwork.image = [UIImage imageWithCGImage:pixels];
            _artwork.contentMode = UIViewContentModeScaleAspectFill;
            _artwork.backgroundColor = UIColor.clearColor;
            CGImageRelease(pixels);
        } else {
            _artwork.image = [UIImage systemImageNamed:@"music.note"];
            _artwork.contentMode = UIViewContentModeCenter;
            _artwork.backgroundColor = UIColor.tertiarySystemFillColor;
        }
    }
}
@end
#endif

#if RHINE_NATIVE_GLASS
namespace {
#ifdef Q_OS_MACOS
using NativeView = NSView;
#else
using NativeView = UIView;
#endif

struct InputMaskRegion {
    QRectF rect;
    double leftRadius = 0.;
    double rightRadius = 0.;
    bool operator==(const InputMaskRegion &) const = default;
};

struct Panel {
    NativeView *container = nil;
    NativeView *glass = nil;
    CALayer *foreground = nil;
    CALayer *progress = nil;
    QRectF progressBounds;
    QJsonArray progressCommands;
    QJsonArray commands;
    QList<qint64> images;
    QList<InputMaskRegion> inputRegions;
    QRectF bounds;
    double radius = 0;
    double pixelScale = 0;
    double inputMaskScale = 0;
    QPointF offset;
    bool dark = false;
#ifdef Q_OS_IOS
    UIViewPropertyAnimator *effectAnimator = nil;
    bool effectStartsVisible = false;
    bool collectionControl = false;
    CALayer *pressHighlight = nil;
    CALayer *pressTarget = nil;
#endif
};

#ifdef Q_OS_IOS
// 仅改变呈现层。原生玻璃不接管 Qt 的命中、拖动和取消事件。
void endPress(Panel &panel) {
    if (!panel.pressHighlight) {
        return;
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    CALayer *highlight = panel.pressHighlight;
    CALayer *target = panel.pressTarget;
    if (target) {
        NSNumber *from = [target.presentationLayer valueForKeyPath:@"transform.scale"];
        [target removeAnimationForKey:@"rhine.press"];
        auto *animation = [CABasicAnimation animationWithKeyPath:@"transform.scale"];
        animation.fromValue = from ?: @1.04;
        animation.toValue = @1.;
        animation.duration = .17;
        animation.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
        [target addAnimation:animation forKey:@"rhine.release"];
    }
    [CATransaction setCompletionBlock:^{
      [highlight removeFromSuperlayer];
    }];
    auto *fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
    fade.fromValue = @1.;
    fade.toValue = @0.;
    fade.duration = .15;
    highlight.opacity = 0.;
    [highlight addAnimation:fade forKey:@"rhine.highlight"];
    panel.pressTarget = nil;
    panel.pressHighlight = nil;
    [CATransaction commit];
}
#endif

void removePanel(Panel &panel) {
#ifdef Q_OS_IOS
    endPress(panel);
    [panel.effectAnimator stopAnimation:YES];
#endif
    [panel.container removeFromSuperview];
    panel = {};
}

/** 创建同窗口玻璃容器，把 HUD 前景放进系统提供的内容视图。 */
void createPanel(Panel &panel, NativeView *target, bool interactive) {
#ifdef Q_OS_MACOS
    if (@available(macOS 26.0, *)) {
        auto *container = [[RhineHudGlassOverlay alloc] initWithFrame:NSZeroRect];
        auto *glass = [[NSGlassEffectView alloc] initWithFrame:NSZeroRect];
        auto *foreground = [[NSView alloc] initWithFrame:NSZeroRect];
        foreground.layer = [CALayer layer];
        foreground.wantsLayer = YES;
        glass.style = NSGlassEffectViewStyleRegular;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
        if (@available(macOS 27.0, *)) {
            glass.effectIsInteractive = interactive;
        }
#else
        Q_UNUSED(interactive);
#endif
        glass.contentView = foreground;
        [container addSubview:glass];
        [target addSubview:container positioned:NSWindowAbove relativeTo:nil];
        panel.container = container;
        panel.glass = glass;
        panel.foreground = foreground.layer;
    }
#else
    Q_UNUSED(interactive);
    if (@available(iOS 26.0, *)) {
        auto *glass = [[UIVisualEffectView alloc] initWithEffect:nil];
        glass.userInteractionEnabled = NO;
        glass.accessibilityElementsHidden = YES;
        auto *foreground = [[UIView alloc] initWithFrame:glass.contentView.bounds];
        foreground.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [glass.contentView addSubview:foreground];
        [target addSubview:glass];
        panel.container = glass;
        panel.glass = glass;
        panel.foreground = foreground.layer;
    }
#endif
    panel.foreground.masksToBounds = YES;
    panel.foreground.cornerCurve = kCACornerCurveContinuous;
}

void layoutPanel(Panel &panel, const QRectF &bounds, double radius, bool dark, NativeView *target) {
    const bool capsule = radius * 2. >= bounds.height() - .5;
#ifdef Q_OS_MACOS
    if (@available(macOS 26.0, *)) {
        const auto y = target.isFlipped ? bounds.top() : NSHeight(target.bounds) - bounds.bottom();
        panel.container.frame = NSMakeRect(bounds.x(), y, bounds.width(), bounds.height());
        auto *glass = (NSGlassEffectView *)panel.glass;
        glass.frame = panel.container.bounds;
        glass.contentView.frame = glass.bounds;
        glass.appearance =
            [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
        glass.cornerRadius = radius;
    }
#else
    if (@available(iOS 26.0, *)) {
        auto *glass = (UIVisualEffectView *)panel.glass;
        glass.bounds = CGRectMake(0., 0., bounds.width(), bounds.height());
        glass.center = CGPointMake(bounds.center().x(), bounds.center().y());
        glass.overrideUserInterfaceStyle = dark ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight;
        glass.cornerConfiguration =
            capsule ? [UICornerConfiguration capsuleConfiguration]
                    : [UICornerConfiguration configurationWithRadius:[UICornerRadius fixedRadius:radius]];
    }
    Q_UNUSED(target);
#endif
    panel.foreground.cornerCurve = capsule ? kCACornerCurveCircular : kCACornerCurveContinuous;
    panel.foreground.cornerRadius = radius;
}

// QML 保留文本输入、系统输入法和焦点。遮罩只为这些前景控件让出显示区域。
QList<InputMaskRegion> pageInputRegions(const QJsonObject &state, const QRectF &bounds) {
    QList<InputMaskRegion> regions;
    const auto add = [&](QRectF area, double leftRadius = 0., double rightRadius = 0.) {
        area = area.intersected(bounds);
        if (!area.isEmpty()) {
            regions.append({area.translated(-bounds.topLeft()), leftRadius, rightRadius});
        }
    };
    const bool glassCase = state["glassCase"].toBool();
    const auto modal = state["modal"].toString();
    const auto settings = state["settingsSearchRect"].toObject();
    const double settingsRadius = glassCase ? settings["height"].toDouble() * 0.5 : 0.;
    add({settings["x"].toDouble(), settings["y"].toDouble(), settings["width"].toDouble(),
         settings["height"].toDouble()},
        settingsRadius, settingsRadius);
    const bool playlistSearch = state["playlistSearchActive"].toBool();
    const double x = state["inputX"].toDouble();
    const double width = state["inputWidth"].toDouble();
    const double offset = state["modalOffset"].toDouble();
    if (modal == "search" || modal == "saved" || playlistSearch) {
        const bool spotlight = state["spotlightSearch"].toBool();
        // 旧式工具栏的顶部说明和左侧刻度由面板绘制。
        const bool inset = !playlistSearch && !spotlight && !glassCase;
        const double left = inset ? 3. : 0.;
        const double top = inset ? 12. : 0.;
        const QRectF rect(x + left, state["inputY"].toDouble(302.) + (playlistSearch ? 0. : offset) + top,
                          width - left, state["inputHeight"].toDouble(54.) - top);
        double leftRadius = 0.;
        double rightRadius = 0.;
        if (glassCase && !spotlight) {
            leftRadius = rect.height() * 0.5;
            rightRadius = playlistSearch ? 0. : rect.height() * 0.5;
        }
        add(rect, leftRadius, rightRadius);
    }
    const bool phoneLogin = state["phoneLogin"].toBool();
    if (phoneLogin || modal == "playlist-form") {
        const double accountTop = 430. + offset;
        const double buttonWidth = 170.;
        // 与 Overlay.qml 的手机号输入框和验证码按钮对齐，保留两者之间的玻璃。
        add({x, accountTop, phoneLogin ? width - 180. : width, 55.});
        if (phoneLogin) {
            add({x + width - buttonWidth, accountTop, buttonWidth, 55.});
            add({x, 541. + offset, width, 55.});
        }
        add({x + width - buttonWidth, (phoneLogin ? 611. : 530.) + offset, buttonWidth, 36.});
    }
    return regions;
}

void addMaskHolePath(CGMutablePathRef path, CGRect rect, CGFloat leftRadius, CGFloat rightRadius) {
    const CGFloat maxRadius = std::min(rect.size.width, rect.size.height) * 0.5;
    const CGFloat lr = std::min(std::max<CGFloat>(0., leftRadius), maxRadius);
    const CGFloat rr = std::min(std::max<CGFloat>(0., rightRadius), maxRadius);
    if (lr <= 0. && rr <= 0.) {
        CGPathAddRect(path, nullptr, rect);
        return;
    }
    if (std::abs(lr - rr) < 0.01) {
        CGPathAddRoundedRect(path, nullptr, rect, lr, lr);
        return;
    }
    const CGFloat minX = CGRectGetMinX(rect);
    const CGFloat maxX = CGRectGetMaxX(rect);
    const CGFloat minY = CGRectGetMinY(rect);
    const CGFloat maxY = CGRectGetMaxY(rect);
    CGPathMoveToPoint(path, nullptr, minX + lr, minY);
    CGPathAddLineToPoint(path, nullptr, maxX - rr, minY);
    if (rr > 0.) {
        CGPathAddArcToPoint(path, nullptr, maxX, minY, maxX, minY + rr, rr);
        CGPathAddLineToPoint(path, nullptr, maxX, maxY - rr);
        CGPathAddArcToPoint(path, nullptr, maxX, maxY, maxX - rr, maxY, rr);
    } else {
        CGPathAddLineToPoint(path, nullptr, maxX, maxY);
    }
    CGPathAddLineToPoint(path, nullptr, minX + lr, maxY);
    if (lr > 0.) {
        CGPathAddArcToPoint(path, nullptr, minX, maxY, minX, maxY - lr, lr);
        CGPathAddLineToPoint(path, nullptr, minX, minY + lr);
        CGPathAddArcToPoint(path, nullptr, minX, minY, minX + lr, minY, lr);
    } else {
        CGPathAddLineToPoint(path, nullptr, minX, minY);
    }
    CGPathCloseSubpath(path);
}

void layoutInputMask(Panel &panel, const QSizeF &size, double scale, const QList<InputMaskRegion> &regions) {
#ifdef Q_OS_MACOS
    if (regions.isEmpty()) {
        panel.container.layer.mask = nil;
        return;
    }
    panel.container.wantsLayer = YES;
    const CGRect frame = CGRectMake(0, 0, size.width(), size.height());
    const auto path = CGPathCreateMutable();
    CGPathAddRect(path, nullptr, frame);
    const auto holes = CGPathCreateMutable();
    for (const auto &region : regions) {
        const auto &r = region.rect;
        const double y = panel.container.isFlipped ? r.y() * scale : size.height() - r.bottom() * scale;
        const CGRect rect = CGRectMake(r.x() * scale, y, r.width() * scale, r.height() * scale);
        addMaskHolePath(holes, rect, region.leftRadius * scale, region.rightRadius * scale);
    }
    auto *mask = [CAShapeLayer layer];
    mask.frame = frame;
    // 性能面板可能与搜索输入重叠。以非零环绕规则合并所有孔，再从玻璃自身轮廓扣除。
    const auto visiblePath = CGPathCreateCopyBySubtractingPath(path, holes, false);
    mask.path = visiblePath;
    CGPathRelease(visiblePath);
    CGPathRelease(holes);
    CGPathRelease(path);
    panel.container.layer.mask = mask;
#else
    if (regions.isEmpty()) {
        panel.glass.maskView = nil;
        return;
    }
    const CGRect frame = CGRectMake(0, 0, size.width(), size.height());
    auto *format = [UIGraphicsImageRendererFormat defaultFormat];
    format.scale = 1.;
    auto *renderer = [[UIGraphicsImageRenderer alloc] initWithBounds:frame format:format];
    UIImage *image = [renderer imageWithActions:^(UIGraphicsImageRendererContext *context) {
        [UIColor.whiteColor setFill];
        [context fillRect:frame];
        CGContextSaveGState(context.CGContext);
        CGContextSetBlendMode(context.CGContext, kCGBlendModeClear);
        const auto holes = CGPathCreateMutable();
        for (const auto &region : regions) {
            const auto &r = region.rect;
            const CGRect rect = CGRectMake(r.x() * scale, r.y() * scale, r.width() * scale,
                                           r.height() * scale);
            addMaskHolePath(holes, rect, region.leftRadius * scale, region.rightRadius * scale);
        }
        CGContextAddPath(context.CGContext, holes);
        CGContextFillPath(context.CGContext);
        CGPathRelease(holes);
        CGContextRestoreGState(context.CGContext);
    }];
    panel.glass.maskView = [[UIImageView alloc] initWithImage:image];
#endif
}

void paintContent(CALayer *layer, const QRectF &bounds, const QJsonArray &commands, double pixelScale,
                  double dpr, Glyphs &glyphs, Host &host) {
    const QSize size(qCeil(bounds.width() * pixelScale), qCeil(bounds.height() * pixelScale));
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.scale(pixelScale, pixelScale);
    painter.translate(-bounds.topLeft());
    glyphs.commands(painter, commands, [&host](QString key) { return host.image(key); }, true);
    painter.end();
    if (CGImageRef pixels = image.toCGImage()) {
        layer.contentsScale = dpr;
        layer.contents = (__bridge id)pixels;
        CGImageRelease(pixels);
    }
}

#ifdef Q_OS_IOS
API_AVAILABLE(ios(26.0))
void updateGlassEffect(Panel &panel, const HudGlassSurface &surface, bool reduced) {
    auto *glass = (UIVisualEffectView *)panel.glass;
    // 页面交叉淡化时保留完整材质，透明度只在外层视图应用一次。
    const double opacity = surface.fadeAsGroup ? 1. : surface.opacity;
    // 资料库工具栏来回切换时共用同一个交互动画。换向只改变进度，
    // 避免在同一拍为每枚胶囊拆除和重建 UIKit 材质树。
    const bool visible = opacity > 0.;
    if (reduced && panel.effectAnimator) {
        [panel.effectAnimator stopAnimation:YES];
        panel.effectAnimator = nil;
        // 中途打开减弱动态效果时，明确落到静态端点。
        glass.effect = visible ? [UIGlassEffect effectWithStyle:UIGlassEffectStyleRegular] : nil;
    }
    if (!panel.effectAnimator && (reduced || !visible || opacity >= 1.)) {
        if (visible && !glass.effect) {
            glass.effect = [UIGlassEffect effectWithStyle:UIGlassEffectStyleRegular];
        }
    } else {
        if (!panel.effectAnimator) {
            panel.effectStartsVisible = glass.effect != nil;
            UIVisualEffect *destination = panel.effectStartsVisible
                                              ? nil : [UIGlassEffect effectWithStyle:UIGlassEffectStyleRegular];
            panel.effectAnimator = [[UIViewPropertyAnimator alloc] initWithDuration:1.
                                                                              curve:UIViewAnimationCurveLinear
                                                                         animations:^{ glass.effect = destination; }];
            panel.effectAnimator.pausesOnCompletion = YES;
            [panel.effectAnimator pauseAnimation];
        }
        const double fraction = panel.effectStartsVisible ? 1. - opacity : opacity;
        if (panel.effectAnimator.fractionComplete != fraction) {
            panel.effectAnimator.fractionComplete = fraction;
        }
    }
    if (glass.hidden == visible) {
        glass.hidden = !visible;
    }
}
#endif

void updatePanel(Panel &panel, const HudGlassSurface &surface, bool dark, bool reduced, bool interactive,
                 NativeView *target, double scale, double dpr, Glyphs &glyphs, Host &host,
                 const QList<InputMaskRegion> &inputRegions, StepOtherTimings *timings) {
    if (!target || surface.bounds.isEmpty() || surface.commands.isEmpty()) {
        removePanel(panel);
        return;
    }
#ifdef Q_OS_IOS
    // extras 按绘制顺序分配。跨页时同一槽位可能从资料库工具栏变成歌单返回键，
    // 不能把前一页正在交互淡出的 UIGlassEffect 连同动画一起交给新控件。
    if (panel.container && panel.collectionControl != surface.collectionControl) {
        removePanel(panel);
    }
    panel.collectionControl = surface.collectionControl;
#endif
    if (!panel.container) {
        createPanel(panel, target, interactive);
        if (timings) {
            ++timings->glassCreated;
        }
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
#ifdef Q_OS_MACOS
    Q_UNUSED(reduced);
    if (panel.container.alphaValue != surface.opacity) {
        panel.container.alphaValue = surface.opacity;
    }
#else
    const CGFloat groupAlpha = surface.fadeAsGroup ? surface.opacity : 1.;
    const float foregroundOpacity = surface.fadeAsGroup ? 1.f : float(surface.opacity);
    if (panel.container.alpha != groupAlpha) {
        panel.container.alpha = groupAlpha;
    }
    if (panel.foreground.opacity != foregroundOpacity) {
        panel.foreground.opacity = foregroundOpacity;
    }
#endif

    const QRectF bounds(surface.bounds.topLeft() * scale, surface.bounds.size() * scale);
    const QPointF offset = QPointF(surface.offsetX, surface.offsetY) * scale;
    const double radius = surface.cornerRadius * scale;
    const double pixelScale = scale * dpr;
    QList<qint64> images;
    for (const auto &value : surface.commands) {
        const auto command = value.toArray();
        const auto op = command.at(0).toString();
        if (op == "image" || op == "rounded-image") {
            images.append(host.image(command.at(1).toString()).cacheKey());
        }
    }
    const bool geometryChanged = bounds != panel.bounds || radius != panel.radius;
    const bool appearanceChanged = dark != panel.dark;
#ifdef Q_OS_IOS
    if (geometryChanged || appearanceChanged || !surface.acceptsInput || offset != panel.offset) {
        endPress(panel);
    }
#endif
    if (geometryChanged || appearanceChanged || offset != panel.offset) {
#ifdef Q_OS_IOS
        if (!geometryChanged && !appearanceChanged) {
            panel.glass.center =
                CGPointMake(bounds.center().x() + offset.x(), bounds.center().y() + offset.y());
        } else
#endif
        {
            layoutPanel(panel, bounds.translated(offset), radius, dark, target);
        }
    }
    if (inputRegions != panel.inputRegions ||
        (!inputRegions.isEmpty() && (bounds.size() != panel.bounds.size() || scale != panel.inputMaskScale))) {
        layoutInputMask(panel, bounds.size(), scale, inputRegions);
        panel.inputRegions = inputRegions;
        panel.inputMaskScale = scale;
    }
    QElapsedTimer phase;
    if (timings) {
        phase.start();
    }
    if (geometryChanged || appearanceChanged || pixelScale != panel.pixelScale ||
        surface.commands != panel.commands || images != panel.images) {
        paintContent(panel.foreground, surface.bounds, surface.commands, pixelScale, dpr, glyphs, host);
        if (timings) {
            ++timings->glassPaints;
        }
    }
    if (surface.progressBounds.isEmpty()) {
        [panel.progress removeFromSuperlayer];
        panel.progress = nil;
    } else if (!panel.progress || geometryChanged || pixelScale != panel.pixelScale ||
               surface.progressBounds != panel.progressBounds || surface.progressCommands != panel.progressCommands) {
        if (!panel.progress) {
            panel.progress = [CALayer layer];
            [panel.foreground addSublayer:panel.progress];
        }
        // 进度子层与主前景等高，macOS 和 iOS 使用同一个原点。
        const auto &area = surface.progressBounds;
        panel.progress.frame = CGRectMake((area.left() - surface.bounds.left()) * scale, 0.,
                                          area.width() * scale, area.height() * scale);
        paintContent(panel.progress, area, surface.progressCommands, pixelScale, dpr, glyphs, host);
        if (timings) {
            ++timings->glassPaints;
        }
    }
    if (timings) {
        timings->glassPaintMs += phase.nsecsElapsed() / 1e6;
    }
    panel.progressBounds = surface.progressBounds;
    panel.progressCommands = surface.progressCommands;
    panel.bounds = bounds;
    panel.offset = offset;
    panel.radius = radius;
    panel.dark = dark;
    panel.pixelScale = pixelScale;
    panel.commands = surface.commands;
    panel.images = std::move(images);
    [CATransaction commit];
#ifdef Q_OS_IOS
    if (@available(iOS 26.0, *)) {
        if (timings) {
            phase.restart();
        }
        updateGlassEffect(panel, surface, reduced || UIAccessibilityIsReduceMotionEnabled());
        if (timings) {
            timings->glassEffectMs += phase.nsecsElapsed() / 1e6;
        }
    }
#endif
}

#ifdef Q_OS_IOS
struct IOSBottomBar {
    RhineHudTabHost *host = nil;
    UITabBarController *controller = nil;
    RhineHudMiniPlayer *miniPlayer = nil;
    UITabAccessory *accessory = nil;
    std::optional<HudGlassTabBar> snapshot;
    qint64 coverKey = 0;
    double inset = 0.;
    // iPhone Duo 展开后迷你栏由这组约束在内容列内摆放；为空时完全交给系统布局。
    NSArray<NSLayoutConstraint *> *columnConstraints = nil;
    NSLayoutConstraint *columnLeading = nil;
    NSLayoutConstraint *columnWidth = nil;
};

API_AVAILABLE(ios(26.0))
void removeBottomBar(IOSBottomBar &bar) {
    [bar.controller willMoveToParentViewController:nil];
    [bar.controller.view removeFromSuperview];
    [bar.host removeFromSuperview];
    [bar.controller removeFromParentViewController];
    bar = {};
}

API_AVAILABLE(ios(26.0))
IOSBottomBar createBottomBar(UIViewController *parent, RhineHudTabDelegate *delegate) {
    auto *tabs = [NSMutableArray<UITab *> arrayWithCapacity:std::size(hudGlassTabs)];
    for (const auto &tab : hudGlassTabs) {
        NSString *identifier = [NSString stringWithUTF8String:tab.route];
        UIImage *image = [UIImage systemImageNamed:[NSString stringWithUTF8String:tab.symbol]];
        auto *item = [[UITab alloc] initWithTitle:[NSString stringWithUTF8String:tab.title]
                                           image:image
                                      identifier:identifier
                          viewControllerProvider:^UIViewController *(UITab *tab) {
            Q_UNUSED(tab);
            auto *page = [[UIViewController alloc] init];
            page.view.backgroundColor = UIColor.clearColor;
            return page;
        }];
        item.accessibilityIdentifier = identifier;
        [tabs addObject:item];
    }

    auto *controller = [[UITabBarController alloc] initWithTabs:tabs];
    controller.delegate = delegate;
    // 禁止滚动时折叠底栏与迷你播放栏，避免列表滚动引发页面布局抖动或异常。
    controller.tabBarMinimizeBehavior = UITabBarMinimizeBehaviorNever;
    auto *host = [[RhineHudTabHost alloc] initWithFrame:CGRectZero];
    host.controller = controller;
    auto *miniPlayer = [[RhineHudMiniPlayer alloc] initWithDelegate:delegate];
    auto *accessory = [[UITabAccessory alloc] initWithContentView:miniPlayer];

    [parent addChildViewController:controller];
    [parent.view addSubview:host];
    UIView *content = controller.view;
    content.backgroundColor = UIColor.clearColor;
    content.translatesAutoresizingMaskIntoConstraints = NO;
    [host addSubview:content];
    [NSLayoutConstraint activateConstraints:@[
        [content.leadingAnchor constraintEqualToAnchor:host.leadingAnchor],
        [content.trailingAnchor constraintEqualToAnchor:host.trailingAnchor],
        [content.topAnchor constraintEqualToAnchor:host.topAnchor],
        [content.bottomAnchor constraintEqualToAnchor:host.bottomAnchor],
    ]];
    [controller didMoveToParentViewController:parent];
    // 一次性挂载底栏与迷你播放栏，后续显隐完全跟随 Qt 转场进度（bar.host.alpha / hidden），
    // 避免 UIKit 自带异步退场/入场动画与列表淡入淡出脱节。
    [controller setTabBarHidden:NO animated:NO];
    [controller setBottomAccessory:accessory animated:NO];
    host.alpha = 0.;
    host.hidden = YES;
    return {host, controller, miniPlayer, accessory};
}

/**
 * iPhone Duo 展开后系统把标签栏移到右侧竖条，并把底部 accessory 限制在窗口中间的一小段。
 * 迷你栏胶囊跟随内容视图的尺寸，所以在内容列内用约束让它与列表左右对齐、占满一行。
 * 标签栏仍在底部时（普通 iPhone、闭合的 Duo）不做任何干预，完全由系统布局。
 */
API_AVAILABLE(ios(26.0))
void placeMiniPlayerInColumn(IOSBottomBar &bar) {
    UIView *container = bar.miniPlayer.superview;
    UIView *reference = bar.controller.view;
    if (!container || !reference.window) {
        return;
    }
    const CGRect layout = bar.controller.contentLayoutGuide.layoutFrame;
    const bool sideTabBar =
        CGRectGetWidth(layout) > 0. && CGRectGetMaxX(layout) < CGRectGetWidth(reference.bounds) - 1.;
    bar.host.accessoryOverflows = sideTabBar;
    if (!sideTabBar) {
        if (bar.columnConstraints) {
            [NSLayoutConstraint deactivateConstraints:bar.columnConstraints];
            bar.columnConstraints = nil;
            bar.columnLeading = nil;
            bar.columnWidth = nil;
            bar.miniPlayer.translatesAutoresizingMaskIntoConstraints = YES;
            bar.miniPlayer.frame = container.bounds;
        }
        return;
    }
    // 左右边距与 Qt 内容保持同一比例，列表与迷你栏边缘对齐。
    const CGFloat margin = 20. * CGRectGetWidth(layout) / 393.;
    const CGFloat left = CGRectGetMinX(layout) + margin;
    const CGFloat width = CGRectGetWidth(layout) - 2. * margin;
    if (!bar.columnConstraints) {
        bar.miniPlayer.translatesAutoresizingMaskIntoConstraints = NO;
        bar.columnLeading = [bar.miniPlayer.leadingAnchor constraintEqualToAnchor:reference.leadingAnchor
                                                                         constant:left];
        bar.columnWidth = [bar.miniPlayer.widthAnchor constraintEqualToConstant:width];
        bar.columnConstraints = @[
            bar.columnLeading,
            bar.columnWidth,
            [bar.miniPlayer.topAnchor constraintEqualToAnchor:container.topAnchor],
            [bar.miniPlayer.heightAnchor constraintEqualToAnchor:container.heightAnchor],
        ];
        [NSLayoutConstraint activateConstraints:bar.columnConstraints];
        return;
    }
    if (bar.columnLeading.constant != left) {
        bar.columnLeading.constant = left;
    }
    if (bar.columnWidth.constant != width) {
        bar.columnWidth.constant = width;
    }
}

API_AVAILABLE(ios(26.0))
void updateBottomBar(IOSBottomBar &bar, UIView *target, RhineHudTabDelegate *delegate,
                     const HudGlassSurface *surface, bool dark, double scale, Host &host) {
    UIViewController *parent = target.window.rootViewController;
    if (!parent) {
        return;
    }
    if (bar.controller && bar.controller.parentViewController != parent) {
        removeBottomBar(bar);
    }
    const double opacity =
        surface && surface->tabBar->presented ? std::clamp(surface->opacity, 0., 1.) : 0.;
    const bool visible = opacity > .001;
    const bool firstPresentation = !bar.controller;
    if (firstPresentation) {
        if (!visible) {
            return;
        }
        bar = createBottomBar(parent, delegate);
    }
    UIView *parentView = bar.host.superview;
    if (!parentView) {
        return;
    }
    const auto baseFrame = [target convertRect:target.bounds toView:parentView];
    const double offsetY = surface ? surface->offsetY * scale : 0.;
    const auto frame = CGRectOffset(baseFrame, 0., offsetY);
    const bool resized = !CGRectEqualToRect(bar.host.frame, frame);
    if (resized) {
        bar.host.frame = frame;
    }
    const auto style = dark ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight;
    if (bar.controller.overrideUserInterfaceStyle != style) {
        bar.controller.overrideUserInterfaceStyle = style;
    }
    if (surface) {
        const auto &state = *surface->tabBar;
        if (state.selectedIndex >= 0 && state.selectedIndex < NSInteger(bar.controller.tabs.count)) {
            UITab *tab = bar.controller.tabs[state.selectedIndex];
            if (bar.controller.selectedTab != tab) {
                bar.controller.selectedTab = tab;
            }
        }
        const QImage cover = state.cover.isEmpty() ? QImage() : host.image(state.cover);
        if (!bar.snapshot || *bar.snapshot != state || bar.coverKey != cover.cacheKey()) {
            [bar.miniPlayer applyState:state artwork:cover];
            bar.snapshot = state;
            bar.coverKey = cover.cacheKey();
        }
    }
    const bool interactive = visible && surface->acceptsInput && opacity >= .99;
    if (bar.host.userInteractionEnabled != interactive) {
        bar.host.userInteractionEnabled = interactive;
    }
    if (bar.host.accessibilityElementsHidden == interactive) {
        bar.host.accessibilityElementsHidden = !interactive;
    }
    const bool visibilityChanged = bar.host.hidden == visible;
    if (visible && (resized || firstPresentation)) {
        [bar.host layoutIfNeeded];
    }
    if (bar.host.alpha != opacity) {
        bar.host.alpha = opacity;
    }
    if (visibilityChanged) {
        bar.host.hidden = !visible;
    }
    if (visible) {
        placeMiniPlayerInColumn(bar);
    }
    if (visible && offsetY == 0. && bar.miniPlayer.window && !CGRectIsEmpty(bar.miniPlayer.bounds)) {
        const CGRect accessory = [bar.miniPlayer convertRect:bar.miniPlayer.bounds toView:target];
        const CGRect layout = [bar.controller.view convertRect:bar.controller.contentLayoutGuide.layoutFrame
                                                        toView:target];
        const double windowHeight = CGRectGetHeight(target.bounds);
        double top = CGRectGetMinY(accessory);
        if (!CGRectIsEmpty(layout)) {
            top = qMin(top, CGRectGetMaxY(layout));
        }
        if (windowHeight > 0. && top > 0. && CGRectGetMaxY(accessory) <= windowHeight) {
            bar.inset = qRound((windowHeight - top) * 1080. / windowHeight);
        }
    }
}
#endif
} // namespace
#endif

struct AppleHudGlass::State {
#if RHINE_NATIVE_GLASS
    __weak NativeView *target = nil;
    Panel page;
    Panel player;
    Panel feedback;
    std::vector<Panel> extras;
    double dpr = 1;
#ifdef Q_OS_IOS
    RhineHudTabDelegate *tabDelegate = nil;
    IOSBottomBar bottomBar;
#endif
#endif
};

AppleHudGlass::AppleHudGlass(std::function<void(QString)> navigate) : m_state(std::make_unique<State>()) {
#if RHINE_NATIVE_GLASS && defined(Q_OS_IOS)
    m_state->tabDelegate = [[RhineHudTabDelegate alloc] init];
    m_state->tabDelegate->navigate = std::move(navigate);
#else
    Q_UNUSED(navigate);
#endif
}

AppleHudGlass::~AppleHudGlass() {
    clear();
}

bool AppleHudGlass::prepare(QWindow *window) {
#if RHINE_NATIVE_GLASS
#ifdef Q_OS_MACOS
    if (!__builtin_available(macOS 26.0, *)) {
        return false;
    }
    constexpr auto platform = "cocoa";
#else
    if (!__builtin_available(iOS 26.0, *)) {
        return false;
    }
    constexpr auto platform = "ios";
#endif
    // QWindow::winId() 在对应 Qt 平台插件中才是可挂载的原生视图。
    static const bool supportsWindow = QGuiApplication::platformName() == QLatin1String(platform) &&
                                       !QCoreApplication::arguments().contains("--capture");
    bool attached = window && window->handle();
#ifdef Q_OS_MACOS
    attached = attached && window->isExposed();
#endif
    if (!supportsWindow || !attached) {
        clear();
        return false;
    }
    NativeView *target = (__bridge NativeView *)reinterpret_cast<void *>(window->winId());
    if (target != m_state->target) {
        clear();
        m_state->target = target;
    }
    m_state->dpr = window->devicePixelRatio();
    const auto bounds = target.bounds;
    const bool hasWindow = target.window != nil;
#ifdef Q_OS_IOS
    if (!target.window.rootViewController) {
        return false;
    }
#endif
    return hasWindow && CGRectGetHeight(bounds) > 0 && CGRectGetWidth(bounds) > 0;
#else
    Q_UNUSED(window);
    return false;
#endif
}

#ifdef Q_OS_IOS
void AppleHudGlass::setPress(QRectF bounds, bool reduced) {
#if RHINE_NATIVE_GLASS
    for (auto &panel : m_state->extras) {
        endPress(panel);
    }
    if (bounds.isEmpty() || !m_state->target) {
        return;
    }
    const double scale = CGRectGetHeight(m_state->target.bounds) / 1080.;
    const QRectF hit(bounds.topLeft() * scale, bounds.size() * scale);
    for (auto it = m_state->extras.rbegin(); it != m_state->extras.rend(); ++it) {
        auto &panel = *it;
        const QRectF glass = panel.bounds.translated(panel.offset);
        if (panel.container.hidden || !glass.contains(hit.center()) || hit.height() > 96.) {
            continue;
        }
        const auto local = glass.intersected(hit).translated(-glass.topLeft());
        const bool whole = local.width() >= glass.width() * .85 && local.height() >= glass.height() * .8;
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        auto *highlight = [CALayer layer];
        highlight.frame = CGRectMake(local.x(), local.y(), local.width(), local.height());
        highlight.cornerRadius = std::min(local.height(), local.width()) * .5;
        highlight.backgroundColor = [UIColor.whiteColor colorWithAlphaComponent:.16].CGColor;
        [panel.foreground addSublayer:highlight];
        panel.pressHighlight = highlight;
        if (!reduced && !UIAccessibilityIsReduceMotionEnabled()) {
            // 共享底板只放大按下区域的高光，单按钮连同玻璃与前景一起放大。
            CALayer *target = whole ? panel.container.layer : highlight;
            [target removeAnimationForKey:@"rhine.release"];
            auto *animation = [CABasicAnimation animationWithKeyPath:@"transform.scale"];
            animation.fromValue = whole ? @1. : @.88;
            animation.toValue = @1.04;
            animation.duration = .09;
            animation.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
            animation.fillMode = kCAFillModeForwards;
            animation.removedOnCompletion = NO;
            [target addAnimation:animation forKey:@"rhine.press"];
            panel.pressTarget = target;
        }
        [CATransaction commit];
        break;
    }
#else
    Q_UNUSED(bounds);
    Q_UNUSED(reduced);
#endif
}
#endif

void AppleHudGlass::clear() {
#if RHINE_NATIVE_GLASS
    removePanel(m_state->page);
    removePanel(m_state->player);
    removePanel(m_state->feedback);
    for (auto &panel : m_state->extras) {
        removePanel(panel);
    }
    m_state->extras.clear();
#ifdef Q_OS_IOS
    if (@available(iOS 26.0, *)) {
        removeBottomBar(m_state->bottomBar);
    }
#endif
    m_state->target = nil;
#endif
}

std::optional<double> AppleHudGlass::bottomBarInset() const {
#if RHINE_NATIVE_GLASS && defined(Q_OS_IOS)
    UIView *target = m_state->target;
    if (target && target.traitCollection.userInterfaceIdiom == UIUserInterfaceIdiomPhone) {
        return m_state->bottomBar.inset;
    }
#endif
    return std::nullopt;
}

void AppleHudGlass::update(const HudGlassSurface &page, const HudGlassSurface &player,
                           const HudGlassSurface &feedback, const QVector<HudGlassSurface> &surfaces,
                           const QJsonObject &state, const QRectF &performancePanelBounds,
                           Glyphs &glyphs, Host &host, StepOtherTimings *timings) {
#if RHINE_NATIVE_GLASS
    NativeView *target = m_state->target;
    const double scale = CGRectGetHeight(target.bounds) / 1080.;
    const bool dark = state["dark"].toBool();
    const bool reduced = state["reduced"].toBool();
    // QML 上报窗口逻辑坐标，玻璃的轮廓和输入遮罩使用舞台坐标。
    const QRectF panelArea = scale > 0.
                                 ? QRectF(performancePanelBounds.topLeft() / scale,
                                          performancePanelBounds.size() / scale)
                                 : QRectF{};
    const auto updateSurface = [&](Panel &panel, const HudGlassSurface &surface, bool interactive,
                                   QList<InputMaskRegion> regions = {}) {
        if (!panelArea.isEmpty()) {
            const auto placedSurface = surface.bounds.translated(surface.offsetX, surface.offsetY);
            const auto overlap = panelArea.intersected(placedSurface);
            if (!overlap.isEmpty()) {
                regions.append({overlap.translated(-placedSurface.topLeft())});
            }
        }
        updatePanel(panel, surface, dark, reduced, interactive, target, scale, m_state->dpr, glyphs, host,
                    regions, timings);
    };
    updateSurface(m_state->page, page, false,
                  page.bounds.isEmpty() ? QList<InputMaskRegion>{} : pageInputRegions(state, page.bounds));
    updateSurface(m_state->player, player, true);
    updateSurface(m_state->feedback, feedback, false);
    size_t count = 0;
    const HudGlassSurface *navigation = nullptr;
    for (const auto &surface : surfaces) {
        if (surface.tabBar.has_value()) {
            navigation = &surface;
            continue;
        }
        if (count == m_state->extras.size()) {
            m_state->extras.emplace_back();
        }
        updateSurface(m_state->extras[count], surface, true);
        ++count;
    }
    size_t retained = count;
#ifdef Q_OS_IOS
    // 歌曲页暂时没有资料库胶囊。只保留尺寸有限的工具栏，不缓存弹窗或整页图像。
    if (state["compactLayout"].toBool() && state["mode"] == "detail" &&
        state["modal"].toString().isEmpty() && !state["viewer"].toBool() &&
        !state["lyricsMode"].toBool()) {
        while (retained < m_state->extras.size() && retained < 4) {
            auto &panel = m_state->extras[retained];
            if (panel.collectionControl || panel.bounds.height() > 64. || panel.bounds.width() > 400. ||
                !panel.images.isEmpty()) {
                break;
            }
            if (!panel.container.hidden) {
                endPress(panel);
                panel.container.hidden = YES;
            }
            ++retained;
        }
    }
#endif
    for (size_t index = retained; index < m_state->extras.size(); ++index) {
        removePanel(m_state->extras[index]);
    }
    m_state->extras.resize(retained);
#ifdef Q_OS_IOS
    if (@available(iOS 26.0, *)) {
        if (state["compactLayout"].toBool()) {
            QElapsedTimer barClock;
            if (timings) {
                barClock.start();
            }
            updateBottomBar(m_state->bottomBar, target, m_state->tabDelegate, navigation, dark, scale, host);
            m_state->bottomBar.miniPlayer.reducedMotion = reduced;
            if (timings) {
                timings->glassBottomBarMs = barClock.nsecsElapsed() / 1e6;
            }
        } else if (m_state->bottomBar.controller) {
            removeBottomBar(m_state->bottomBar);
        }
    }
#else
    Q_UNUSED(navigation);
#endif
#else
    Q_UNUSED(page);
    Q_UNUSED(player);
    Q_UNUSED(feedback);
    Q_UNUSED(surfaces);
    Q_UNUSED(state);
    Q_UNUSED(performancePanelBounds);
    Q_UNUSED(timings);
    Q_UNUSED(glyphs);
    Q_UNUSED(host);
#endif
}

#ifdef Q_OS_DARWIN
QImage renderAppleSymbol(const QString &name, double pointSize, const QString &weight, double pixelScale) {
    if (name.isEmpty() || pointSize <= 0.) {
        return {};
    }
    const double scale = std::clamp(pixelScale, 1., 6.);
    NSString *symbolName = name.toNSString();
#ifdef Q_OS_MACOS
    if (@available(macOS 11.0, *)) {
        NSImage *symbol = [NSImage imageWithSystemSymbolName:symbolName accessibilityDescription:nil];
        if (!symbol) {
            return {};
        }
        NSFontWeight fontWeight = NSFontWeightRegular;
        if (weight == QLatin1String("medium")) {
            fontWeight = NSFontWeightMedium;
        } else if (weight == QLatin1String("semibold") || weight == QLatin1String("demibold")) {
            fontWeight = NSFontWeightSemibold;
        } else if (weight == QLatin1String("bold")) {
            fontWeight = NSFontWeightBold;
        }
        auto *config = [NSImageSymbolConfiguration configurationWithPointSize:pointSize weight:fontWeight];
        NSImage *configured = [symbol imageWithSymbolConfiguration:config];
        if (!configured) {
            configured = symbol;
        }
        const NSSize logicalSize = configured.size;
        if (logicalSize.width <= 0. || logicalSize.height <= 0.) {
            return {};
        }
        const int width = std::max(1, qCeil(logicalSize.width * scale));
        const int height = std::max(1, qCeil(logicalSize.height * scale));
        QImage result(width, height, QImage::Format_ARGB32_Premultiplied);
        result.fill(Qt::transparent);
        CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
        CGContextRef cg =
            CGBitmapContextCreate(result.bits(), width, height, 8, result.bytesPerLine(), colorSpace,
                                  kCGBitmapByteOrder32Host | kCGImageAlphaPremultipliedFirst);
        CGColorSpaceRelease(colorSpace);
        if (!cg) {
            return {};
        }
        CGContextScaleCTM(cg, double(width) / logicalSize.width, double(height) / logicalSize.height);
        NSGraphicsContext *previous = [NSGraphicsContext currentContext];
        NSGraphicsContext *nsCtx = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:NO];
        if (nsCtx) {
            [NSGraphicsContext setCurrentContext:nsCtx];
            [[NSColor blackColor] set];
            [configured drawInRect:NSMakeRect(0., 0., logicalSize.width, logicalSize.height)
                          fromRect:NSZeroRect
                         operation:NSCompositingOperationSourceOver
                          fraction:1.];
            [NSGraphicsContext setCurrentContext:previous];
        }
        CGContextRelease(cg);
        result.setDevicePixelRatio(scale);
        return result;
    }
    return {};
#elif defined(Q_OS_IOS)
    UIImageSymbolWeight symbolWeight = UIImageSymbolWeightRegular;
    if (weight == QLatin1String("medium")) {
        symbolWeight = UIImageSymbolWeightMedium;
    } else if (weight == QLatin1String("semibold") || weight == QLatin1String("demibold")) {
        symbolWeight = UIImageSymbolWeightSemibold;
    } else if (weight == QLatin1String("bold")) {
        symbolWeight = UIImageSymbolWeightBold;
    }
    auto *config = [UIImageSymbolConfiguration configurationWithPointSize:pointSize weight:symbolWeight];
    UIImage *configured = [UIImage systemImageNamed:symbolName withConfiguration:config];
    if (!configured) {
        return {};
    }
    const CGSize logicalSize = configured.size;
    if (logicalSize.width <= 0. || logicalSize.height <= 0.) {
        return {};
    }
    UIGraphicsImageRendererFormat *format = [UIGraphicsImageRendererFormat defaultFormat];
    format.scale = scale;
    format.opaque = NO;
    auto *renderer = [[UIGraphicsImageRenderer alloc] initWithSize:logicalSize format:format];
    UIImage *rendered = [renderer imageWithActions:^(UIGraphicsImageRendererContext *context) {
        Q_UNUSED(context);
        [[UIColor blackColor] set];
        [configured drawInRect:CGRectMake(0., 0., logicalSize.width, logicalSize.height)];
    }];
    CGImageRef cgImage = rendered.CGImage;
    if (!cgImage) {
        return {};
    }
    const int width = std::max(1, int(CGImageGetWidth(cgImage)));
    const int height = std::max(1, int(CGImageGetHeight(cgImage)));
    QImage result(width, height, QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
    CGContextRef cg =
        CGBitmapContextCreate(result.bits(), width, height, 8, result.bytesPerLine(), colorSpace,
                              kCGBitmapByteOrder32Host | kCGImageAlphaPremultipliedFirst);
    CGColorSpaceRelease(colorSpace);
    if (!cg) {
        return {};
    }
    CGContextDrawImage(cg, CGRectMake(0., 0., width, height), cgImage);
    CGContextRelease(cg);
    result.setDevicePixelRatio(scale);
    return result;
#else
    return {};
#endif
}
#endif
