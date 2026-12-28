#include "IOSWindow.h"
#include "Engine.h"
#include <QGuiApplication>
#include <QPointer>
#include <QQuickWindow>
#include <QString>
#include <QWindow>
#include <atomic>
#import <UIKit/UIKit.h>
#if __IPHONE_OS_VERSION_MAX_ALLOWED >= 270100
#import <UIKit/UIHingeInteraction.h>
#endif

namespace {
std::atomic<NSInteger> ioScreenHingeStatus{0};

bool isIOSPad() {
    return [UIDevice currentDevice].userInterfaceIdiom == UIUserInterfaceIdiomPad;
}

/** 只在铰链闭合前保持 iPhone 竖屏。 */
bool isIOSHingeExpandedStatus(NSInteger status) {
#if __IPHONE_OS_VERSION_MAX_ALLOWED >= 270100
    if (@available(iOS 27.1, *)) {
        return status == UIHingeStatusPartiallyOpen || status == UIHingeStatusFullyOpen;
    }
#endif
    return false;
}

bool isIOSHingeExpanded() {
    return isIOSHingeExpandedStatus(ioScreenHingeStatus.load());
}

UIInterfaceOrientationMask supportedIOSInterfaceOrientations() {
    if (isIOSPad() || isIOSHingeExpanded()) {
        return UIInterfaceOrientationMaskLandscape;
    }
    return UIInterfaceOrientationMaskPortrait;
}

/** 应用铰链方向 */
void applyIOSHingeOrientation(QWindow *window) {
    if (!window || !window->handle()) {
        return;
    }
    UIView *nativeView = (__bridge UIView *)reinterpret_cast<void *>(window->winId());
    UIWindow *nativeWindow = nativeView.window;
    UIViewController *controller = nativeWindow.rootViewController;
    [UIView performWithoutAnimation:^{
      [controller setNeedsUpdateOfSupportedInterfaceOrientations];
    }];
}

/** 铰链变化后重新求值方向掩码 */
void installIOSHingeObserver(QWindow *window) {
#if __IPHONE_OS_VERSION_MAX_ALLOWED >= 270100
    if (@available(iOS 27.1, *)) {
        if (!window || !window->handle()) {
            return;
        }
        UIView *nativeView = (__bridge UIView *)reinterpret_cast<void *>(window->winId());
        for (id<UIInteraction> interaction in nativeView.interactions) {
            if ([interaction isKindOfClass:UIHingeInteraction.class]) {
                return;
            }
        }

        QPointer<QWindow> guardedWindow(window);
        UIHingeInteraction *interaction = [[UIHingeInteraction alloc] initWithUpdateHandler:^(
            UIHingeInteraction *, UIHingeInteractionUpdate *update) {
          // nil 表示显示面正在切换，不能据此触发旋转。
          if (!update.hinge) {
              return;
          }
          if (update.hinge.status == UIHingeStatusUnknown) {
              return;
          }
          const NSInteger nextStatus = update.hinge.status;
          const NSInteger previousStatus = ioScreenHingeStatus.exchange(nextStatus);
          if (previousStatus == nextStatus) {
              return;
          }
          const bool wasExpanded = isIOSHingeExpandedStatus(previousStatus);
          const bool isExpanded = isIOSHingeExpandedStatus(nextStatus);
          if (wasExpanded == isExpanded) {
              return;
          }
          QWindow *target = guardedWindow.data();
          if (!target || !target->handle()) {
              return;
          }
          showIOSWindow(target);
          applyIOSHingeOrientation(target);
        }];
        [nativeView addInteraction:interaction];
    }
#else
    Q_UNUSED(window);
#endif
}
} // namespace

@interface QIOSApplicationDelegate : UIResponder <UIApplicationDelegate>
@end

@interface QIOSApplicationDelegate (RhineIOSOrientation)
@end

@implementation QIOSApplicationDelegate (RhineIOSOrientation)

- (UIInterfaceOrientationMask)application:(UIApplication *)application
        supportedInterfaceOrientationsForWindow:(UIWindow *)window {
    (void)application;
    (void)window;
    return supportedIOSInterfaceOrientations();
}

@end

@interface QIOSWindowSceneDelegate : NSObject <UIWindowSceneDelegate>
@end

@interface QIOSWindowSceneDelegate (RhineIOSOrientation)
- (UIInterfaceOrientationMask)supportedInterfaceOrientationsForWindowScene:(UIWindowScene *)windowScene
    API_AVAILABLE(ios(27.0));
@end

@implementation QIOSWindowSceneDelegate (RhineIOSOrientation)

- (UIInterfaceOrientationMask)supportedInterfaceOrientationsForWindowScene:(UIWindowScene *)windowScene {
    (void)windowScene;
    return supportedIOSInterfaceOrientations();
}

@end

/** 普通 iPhone 竖屏显示系统状态栏，展开的 Duo 和 iPad 保持横屏全屏。 */
void showIOSWindow(QWindow *window) {
    const auto orientation = isIOSPad() || isIOSHingeExpanded() ? Qt::LandscapeOrientation : Qt::PortraitOrientation;
    window->reportContentOrientationChange(orientation);
    if (orientation == Qt::PortraitOrientation) {
        // 最大化保留系统状态栏，内容仍延伸至屏幕边缘，避免重复扣除顶部安全区。
        window->setFlag(Qt::ExpandedClientAreaHint);
        window->showMaximized();
    } else {
        window->showFullScreen();
    }
}

/**
 * 透明穿透的 UIScrollView 代理：利用 iOS 系统原生的状态栏 / 灵动岛点击回到顶部机制，
 * 拦截滚动请求并转交给 Qt HUD 列表，自身不拦截任何触摸事件。
 */
@interface RhineStatusBarScrollProxy : UIScrollView <UIScrollViewDelegate>
@property(nonatomic, assign) QPointer<Engine> engine;
@end

@implementation RhineStatusBarScrollProxy

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.delegate = self;
        self.scrollsToTop = YES;
        self.scrollEnabled = YES;
        self.bounces = NO;
        self.showsVerticalScrollIndicator = NO;
        self.showsHorizontalScrollIndicator = NO;
        self.backgroundColor = UIColor.clearColor;
        self.userInteractionEnabled = YES;
        self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        self.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
        self.contentSize = CGSizeMake(1, 2000);
        self.contentOffset = CGPointMake(0, 100);
    }
    return self;
}

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    (void)point;
    (void)event;
    return nil;
}

- (BOOL)scrollViewShouldScrollToTop:(UIScrollView *)scrollView {
    (void)scrollView;
    Engine *target = self.engine.data();
    if (target) {
        dispatch_async(dispatch_get_main_queue(), ^{
          if (Engine *live = self.engine.data()) {
              live->scrollToTop();
          }
        });
    }
    return NO;
}

@end

void installIOSStatusBarScrollProxy(QWindow *window, Engine *backend) {
    if (!window || !window->handle() || !backend) {
        return;
    }
    UIView *nativeView = (__bridge UIView *)reinterpret_cast<void *>(window->winId());
    if (!nativeView) {
        return;
    }
    for (UIView *subview in nativeView.subviews) {
        if ([subview isKindOfClass:RhineStatusBarScrollProxy.class]) {
            ((RhineStatusBarScrollProxy *)subview).engine = QPointer(backend);
            return;
        }
    }
    RhineStatusBarScrollProxy *proxy = [[RhineStatusBarScrollProxy alloc] initWithFrame:nativeView.bounds];
    proxy.engine = QPointer(backend);
    [nativeView insertSubview:proxy atIndex:0];
}

void configureIOSWindow(QWindow *window, Engine *backend) {
    showIOSWindow(window);
    installIOSHingeObserver(window);
    installIOSStatusBarScrollProxy(window, backend);
    if (auto *quick = qobject_cast<QQuickWindow *>(window)) {
        QObject::connect(qGuiApp, &QGuiApplication::applicationStateChanged, quick,
                         [engine = QPointer(backend)](Qt::ApplicationState state) {
                             if (!engine) {
                                 return;
                             }
                             engine->setVisible(state == Qt::ApplicationActive);
                             // 只释放可重建的 CPU 缓存。场景图与 GPU 由 Qt Quick 自己随窗口收束。
                             if (state == Qt::ApplicationSuspended) {
                                 engine->trimMemory();
                             }
                         });
        backend->setVisible(QGuiApplication::applicationState() == Qt::ApplicationActive);
    }
}

namespace {
UIWindow *nativeWindow(QWindow *window) {
    if (!window || !window->isExposed() || !window->handle()) {
        return nil;
    }
    UIView *view = (__bridge UIView *)reinterpret_cast<void *>(window->winId());
    return view.window;
}
} // namespace

/** 从真正上屏的 Qt 窗口展示分享面板，兼容使用离屏 QML 的 Metal 呈现层。 */
bool shareIOSFile(const QString &path, std::function<void()> finished) {
    if (QGuiApplication::applicationState() != Qt::ApplicationActive) {
        return false;
    }

    UIWindow *window = nativeWindow(QGuiApplication::focusWindow());
    if (!window) {
        for (auto *candidate : QGuiApplication::topLevelWindows()) {
            window = nativeWindow(candidate);
            if (window) {
                break;
            }
        }
    }

    UIViewController *presenter = window.rootViewController;
    while (presenter.presentedViewController) {
        presenter = presenter.presentedViewController;
    }
    if (!presenter.viewIfLoaded.window || presenter.isBeingDismissed || presenter.isBeingPresented ||
        [presenter isKindOfClass:UIActivityViewController.class]) {
        return false;
    }

    NSURL *file = [NSURL fileURLWithPath:path.toNSString() isDirectory:NO];
    UIActivityViewController *sheet = [[UIActivityViewController alloc] initWithActivityItems:@[ file ]
                                                                        applicationActivities:nil];
    sheet.completionWithItemsHandler = ^(UIActivityType, BOOL, NSArray *, NSError *) {
      dispatch_async(dispatch_get_main_queue(), ^{
        finished();
      });
    };
    if ([UIDevice currentDevice].userInterfaceIdiom == UIUserInterfaceIdiomPad) {
        sheet.modalPresentationStyle = UIModalPresentationPopover;
        UIPopoverPresentationController *popover = sheet.popoverPresentationController;
        popover.sourceView = presenter.view;
        const CGRect bounds = presenter.view.bounds;
        popover.sourceRect = CGRectMake(CGRectGetMidX(bounds), CGRectGetMidY(bounds), 1, 1);
        popover.permittedArrowDirections = 0;
    }
    [presenter presentViewController:sheet animated:YES completion:nil];
    return true;
}
