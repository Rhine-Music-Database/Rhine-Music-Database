#import "Loopback.h"
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

static BOOL flag(NSString *arg) {
    return [NSProcessInfo.processInfo.arguments containsObject:arg];
}

static BOOL isLab(NSURL *url) {
    return [url.absoluteString isEqualToString:[LabOrigin stringByAppendingString:@"/"]];
}

static BOOL isAuthorizationURL(NSURL *url) {
    if ([url.absoluteString isEqualToString:@"about:blank"]) return YES;
    if (![url.scheme isEqualToString:@"https"] || url.user || url.password ||
        (url.port && url.port.integerValue != 443)) return NO;
    NSString *host = url.host.lowercaseString;
    return [host isEqualToString:@"apple.com"] || [host hasSuffix:@".apple.com"] ||
           [host isEqualToString:@"apple.com.cn"] || [host hasSuffix:@".apple.com.cn"];
}

@interface Lab : NSObject <NSApplicationDelegate, NSWindowDelegate, WKNavigationDelegate,
                           WKUIDelegate, WKScriptMessageHandlerWithReply>
@property(strong) NSWindow *window;
@property(strong) WKWebView *view;
@property(strong) NSWindow *popup;
@property(strong) nw_listener_t listener;
@property BOOL testing;
@end

@implementation Lab
- (void)fail:(NSString *)message {
    if (self.testing) {
        fprintf(stderr, "%s\n", message.UTF8String);
        exit(1);
    }
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = @"无法启动 Rhine Music Lab";
    alert.informativeText = message;
    [alert runModal];
    [NSApp terminate:nil];
}

- (void)installMenus {
    NSMenu *bar = [[NSMenu alloc] init];
    NSMenu *app = [[NSMenu alloc] initWithTitle:@"Rhine Music Lab"];
    [bar addItemWithTitle:@"" action:nil keyEquivalent:@""].submenu = app;
    [app addItemWithTitle:@"在默认浏览器中对照…" action:@selector(openBrowser:) keyEquivalent:@"b"].target = self;
    [app addItemWithTitle:@"重置临时会话" action:@selector(reset:) keyEquivalent:@"r"].target = self;
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"关闭窗口" action:@selector(performClose:) keyEquivalent:@"w"];
    [app addItemWithTitle:@"退出 Rhine Music Lab" action:@selector(terminate:) keyEquivalent:@"q"];
    NSMenu *edit = [[NSMenu alloc] initWithTitle:@"编辑"];
    [bar addItemWithTitle:@"" action:nil keyEquivalent:@""].submenu = edit;
    [edit addItemWithTitle:@"撤销" action:@selector(undo:) keyEquivalent:@"z"];
    [edit addItemWithTitle:@"剪切" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"复制" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"粘贴" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"全选" action:@selector(selectAll:) keyEquivalent:@"a"];
    NSApp.mainMenu = bar;
}

- (void)openBrowser:(id)sender {
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = @"用默认浏览器做对照？";
    alert.informativeText = @"浏览器会打开同一份本机页面并自动获取开发者令牌。浏览器有独立的授权和存储，测试后请断开授权并关闭标签页。";
    [alert addButtonWithTitle:@"打开浏览器"];
    [alert addButtonWithTitle:@"取消"];
    if ([alert runModal] == NSAlertFirstButtonReturn) {
        [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:LabOrigin]];
    }
}

- (void)reset:(id)sender {
    [self.popup close];
    [self.view.configuration.userContentController removeScriptMessageHandlerForName:@"rhineLab"
                                                                       contentWorld:WKContentWorld.pageWorld];
    [self.view stopLoading];
    WKWebViewConfiguration *configuration = [[WKWebViewConfiguration alloc] init];
    configuration.websiteDataStore = WKWebsiteDataStore.nonPersistentDataStore;
    [configuration.userContentController addScriptMessageHandlerWithReply:self
        contentWorld:WKContentWorld.pageWorld name:@"rhineLab"];
    self.view = [[WKWebView alloc] initWithFrame:self.window.contentView.bounds configuration:configuration];
    self.view.UIDelegate = self;
    self.view.navigationDelegate = self;
    self.window.contentView = self.view;
    [self.view loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[LabOrigin stringByAppendingString:@"/"]]]];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    self.testing = flag(@"--self-test") || flag(@"--probe") || flag(@"--probe-edge");
    [NSApp setActivationPolicy:self.testing ? NSApplicationActivationPolicyAccessory : NSApplicationActivationPolicyRegular];
    [self installMenus];
    __weak Lab *owner = self;
    self.listener = StartLabServer(^(BOOL success) {
        Lab *lab = owner;
        if (!success) {
            [lab fail:@"无法独占本机端口 18769。请先退出已打开的验证工具，或检查端口占用。"];
            return;
        }
        if (lab.window) return;
        NSRect rect = NSMakeRect(0, 0, flag(@"--narrow") ? 660 : 1070, 760);
        lab.window = [[NSWindow alloc] initWithContentRect:rect styleMask:NSWindowStyleMaskTitled |
            NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
            backing:NSBackingStoreBuffered defer:NO];
        lab.window.releasedWhenClosed = NO;
        lab.window.delegate = lab;
        lab.window.title = @"Rhine Music Lab";
        lab.window.contentMinSize = NSMakeSize(580, 500);
        if (lab.testing) {
            lab.window.appearance = [NSAppearance appearanceNamed:flag(@"--dark") ? NSAppearanceNameDarkAqua
                                                                                : NSAppearanceNameAqua];
        }
        [lab.window center];
        [lab reset:nil];
        if (!lab.testing) {
            [lab.window makeKeyAndOrderFront:nil];
            [NSApp activate];
        }
    });
    if (self.testing) {
        int timeout = flag(@"--probe-edge") ? 80 : 35;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, timeout * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            [self fail:@"WKWebView 自检超时。"];
        });
    }
}

// No generic native RPC and no token handling. An authorization popup shares
// WebKit's configuration with the opener, but has no access to this capability.
- (void)userContentController:(WKUserContentController *)controller
        didReceiveScriptMessage:(WKScriptMessage *)message
                   replyHandler:(void (^)(id, NSString *))reply {
    if (message.webView != self.view || !message.frameInfo.mainFrame || !isLab(message.frameInfo.request.URL) ||
        ![message.body isEqual:@"ping"]) {
        reply(nil, @"denied");
        return;
    }
    reply(self.testing ? @"WKWebView-test" : @"WKWebView", nil);
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)action
    decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
    NSURL *url = action.request.URL;
    BOOL allow = !action.targetFrame || !action.targetFrame.mainFrame ||
                 (webView == self.view ? isLab(url) : isAuthorizationURL(url));
    decide(allow ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}

- (WKWebView *)webView:(WKWebView *)opener createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration
    forNavigationAction:(WKNavigationAction *)action windowFeatures:(WKWindowFeatures *)features {
    if (self.popup || opener != self.view || !isLab(opener.URL) ||
        (action.request.URL && !isAuthorizationURL(action.request.URL))) return nil;
    NSRect rect = NSMakeRect(0, 0, 580, 700);
    self.popup = [[NSWindow alloc] initWithContentRect:rect styleMask:NSWindowStyleMaskTitled |
        NSWindowStyleMaskClosable | NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    self.popup.releasedWhenClosed = NO;
    self.popup.delegate = self;
    self.popup.title = @"Apple Music 授权";
    WKWebView *child = [[WKWebView alloc] initWithFrame:rect configuration:configuration];
    child.navigationDelegate = self;
    child.UIDelegate = self;
    self.popup.contentView = child;
    [self.popup center];
    [self.popup makeKeyAndOrderFront:nil];
    return child;
}

- (void)webViewDidClose:(WKWebView *)webView {
    if (webView == self.popup.contentView) [self.popup close];
}

- (void)windowWillClose:(NSNotification *)notification {
    if (notification.object == self.popup) {
        self.popup = nil;
        [self.view evaluateJavaScript:@"window.dispatchEvent(new Event('authorization-window-closed'))"
                      completionHandler:nil];
    } else if (notification.object == self.window) {
        [NSApp terminate:nil];
    }
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView {
    if (webView != self.view) [self.popup close];
    else if (self.testing) [self fail:@"WebKit 进程已退出。"];
    else [self reset:nil];
}

- (void)webView:(WKWebView *)webView didFailProvisionalNavigation:(WKNavigation *)navigation
      withError:(NSError *)error {
    if (webView == self.view && error.code != NSURLErrorCancelled) [self fail:@"本机页面加载失败。"];
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation {
    if (webView != self.view) {
        if (webView == self.popup.contentView && webView.URL.host) self.popup.title = webView.URL.host;
        return;
    }
    if (!self.testing || !isLab(webView.URL)) return;
    NSString *check = @"if (document.readyState !== 'complete') {"
                       "await new Promise(done => window.addEventListener('load', done, {once: true}));"
                       "} return await window.labCheck(probe, edge);";
    BOOL edge = flag(@"--probe-edge");
    [webView callAsyncJavaScript:check arguments:@{@"probe": @(flag(@"--probe")), @"edge": @(edge)}
                         inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *error) {
        if (error || ![result isKindOfClass:NSDictionary.class]) {
            fprintf(stderr, "WKWebView: %s %ld, line %ld\n", error.domain.UTF8String, (long)error.code,
                    (long)[error.userInfo[@"WKJavaScriptExceptionLineNumber"] integerValue]);
            [self fail:@"页面或脚本自检失败。"];
            return;
        }
        NSArray *keys = @[@"bridge", @"secure", @"eme", @"layout", @"sdk"];
        if (edge) keys = [keys arrayByAddingObjectsFromArray:@[@"edge", @"configured", @"appleApi"]];
        for (NSString *key in keys) {
            printf("%s=%s\n", key.UTF8String, [result[key] isEqual:@YES] ? "yes" : "no");
        }
        int status = [result[@"ok"] isEqual:@YES] ? 0 : 1;
        if (edge && status) {
            NSString *code = result[@"lastError"];
            if ([code isKindOfClass:NSString.class] && code.length > 0 && code.length < 48 &&
                [code rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:
                    @"ABCDEFGHIJKLMNOPQRSTUVWXYZ_"].invertedSet].location == NSNotFound) {
                fprintf(stderr, "error=%s\n", code.UTF8String);
            }
        }
        NSArray *args = NSProcessInfo.processInfo.arguments;
        NSUInteger index = [args indexOfObject:@"--snapshot"];
        if (index == NSNotFound || index + 1 >= args.count) exit(status);
        [webView takeSnapshotWithConfiguration:nil completionHandler:^(NSImage *image, NSError *captureError) {
            if (captureError || !image) exit(2);
            NSBitmapImageRep *bitmap = [NSBitmapImageRep imageRepWithData:image.TIFFRepresentation];
            NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            if (![png writeToFile:args[index + 1] options:NSDataWritingWithoutOverwriting error:nil]) exit(2);
            exit(status);
        }];
    }];
}
@end

int main(void) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        __attribute__((objc_precise_lifetime)) Lab *delegate = [[Lab alloc] init];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
