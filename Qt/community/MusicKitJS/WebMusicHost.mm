#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import "WebMusicFrame.h"
#include <signal.h>
#include <unistd.h>

// 页面由应用包提供，无监听端口。来源与签发服务的允许列表严格一致。
static NSString *const PageURL = @"http://127.0.0.1:18769/";
static const NSUInteger FrameLimit = 1024 * 1024;

static BOOL authorizationURL(NSURL *url) {
    if ([url.absoluteString isEqualToString:@"about:blank"]) {
        return YES;
    }
    if (![url.scheme isEqualToString:@"https"] || url.user || url.password ||
        (url.port && url.port.integerValue != 443)) {
        return NO;
    }
    NSString *host = url.host.lowercaseString;
    return [host isEqualToString:@"apple.com"] || [host hasSuffix:@".apple.com"] ||
           [host isEqualToString:@"apple.com.cn"] || [host hasSuffix:@".apple.com.cn"];
}

// 仅回传约定的错误类别和状态值，不将 SDK 异常、脚本消息或请求内容写入管道。
static NSString *safeError(id value) {
    static NSArray<NSString *> *codes = @[
        @"AUTH", @"CANCELLED", @"DENIED", @"SUBSCRIPTION", @"DRM", @"NO_CATALOG", @"UNAVAILABLE", @"NETWORK",
        @"TIMEOUT", @"RATE", @"SIZE", @"HOST", @"UNSUPPORTED", @"PLAYBACK", @"DEVELOPER", @"INVALID_RESPONSE",
        @"SESSION"
    ];
    return [value isKindOfClass:NSString.class] && [codes containsObject:value] ? value : @"HOST";
}

static void stopHost();

static void writeFrame(NSDictionary *frame, BOOL allowParts = NO) {
    NSData *bytes = encodeWebMusicFrame(frame);
    if (!bytes) {
        exit(2);
    }
    // 大歌单按原始 JSON 字节拆分，允许跨 UTF-8 字符边界。每个分片仍遵循 1 MiB 限制。
    if (allowParts && bytes.length > FrameLimit && bytes.length <= 32 * FrameLimit) {
        for (NSUInteger offset = 0; offset < bytes.length; offset += FrameLimit / 2) {
            @autoreleasepool {
                const auto length = MIN(FrameLimit / 2, bytes.length - offset);
                NSData *part = [bytes subdataWithRange:NSMakeRange(offset, length)];
                writeFrame(@{
                    @"v" : @1,
                    @"id" : frame[@"id"],
                    @"offset" : @(offset),
                    @"part" : [part base64EncodedStringWithOptions:0],
                    @"last" : @(offset + length == bytes.length)
                });
            }
        }
        return;
    }
    if (bytes.length > FrameLimit) {
        if (!frame[@"id"]) {
            exit(2);
        }
        writeFrame(@{@"v" : @1, @"id" : frame[@"id"], @"error" : @"SIZE"});
        return;
    }
    if (fwrite(bytes.bytes, 1, bytes.length, stdout) != bytes.length || fputc('\n', stdout) == EOF ||
        fflush(stdout) != 0) {
        stopHost();
    }
}

@interface WebMusicHost : NSObject <NSApplicationDelegate, NSWindowDelegate, WKNavigationDelegate,
                                    WKUIDelegate, WKScriptMessageHandlerWithReply>
@property(nonatomic, strong) NSWindow *window;
@property(nonatomic, strong) NSWindow *popup;
@property(nonatomic, strong) WKWebView *web;
@property(nonatomic, strong) NSMutableArray<NSDictionary *> *waiting;
@property(nonatomic, strong) NSMutableData *buffer;
@property(nonatomic, strong) NSString *html;
@property(nonatomic) BOOL ready;
@property(nonatomic) BOOL opening;
@property(nonatomic) BOOL login;
@property(nonatomic) BOOL popupOpened;
@property(nonatomic) BOOL loggingOut;
@property(nonatomic) NSInteger running;
@end

// 管道断开后先释放页面，等持久档案完成存储查询。这个独立宿主无需保存 AppKit 窗口状态，
// 每帧也已显式 fflush。完成清理即退出，避免 AppKit 在终止通知后阻塞到父进程强杀。
static void stopHost() {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      dispatch_async(dispatch_get_main_queue(), ^{
        WebMusicHost *host = (WebMusicHost *)NSApp.delegate;
        WKWebsiteDataStore *store = host.web.configuration.websiteDataStore;
        host.popup.contentView = nil;
        host.window.contentView = nil;
        host.web = nil;
        if (!store.isPersistent) {
            _exit(0);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
          [store fetchDataRecordsOfTypes:[NSSet setWithObject:WKWebsiteDataTypeLocalStorage]
                       completionHandler:^(NSArray<WKWebsiteDataRecord *> *) {
                         _exit(0);
                       }];
        });
      });
      // 父进程异常退出且 WebKit 无响应时，保证不会遗留可继续播放的进程。
      dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC),
                     dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                       _exit(0);
                     });
    });
}

@implementation WebMusicHost

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    self.buffer = [NSMutableData data];
    self.waiting = [NSMutableArray array];
    NSURL *page = [NSBundle.mainBundle URLForResource:@"player" withExtension:@"html"];
    self.html = [NSString stringWithContentsOfURL:page encoding:NSUTF8StringEncoding error:nil];
    if (!self.html) {
        exit(2);
    }
    NSMenu *bar = [NSMenu new];
    NSMenu *edit = [[NSMenu alloc] initWithTitle:@"编辑"];
    [bar addItemWithTitle:@"" action:nil keyEquivalent:@""].submenu = [NSMenu new];
    [bar addItemWithTitle:@"" action:nil keyEquivalent:@""].submenu = edit;
    [edit addItemWithTitle:@"剪切" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"复制" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"粘贴" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"全选" action:@selector(selectAll:) keyEquivalent:@"a"];
    NSMenu *windows = [[NSMenu alloc] initWithTitle:@"窗口"];
    [bar addItemWithTitle:@"" action:nil keyEquivalent:@""].submenu = windows;
    [windows addItemWithTitle:@"关闭" action:@selector(performClose:) keyEquivalent:@"w"];
    NSApp.mainMenu = bar;
    // 私有管道关闭即停止播放，服务崩溃时不留下可发声的子进程。
    NSFileHandle.fileHandleWithStandardInput.readabilityHandler = ^(NSFileHandle *handle) {
      NSData *bytes = handle.availableData;
      if (!bytes.length) {
          handle.readabilityHandler = nil;
          stopHost();
          return;
      }
      dispatch_async(dispatch_get_main_queue(), ^{
        [self read:bytes];
      });
    };
}

- (void)read:(NSData *)bytes {
    [self.buffer appendData:bytes];
    while (self.buffer.length) {
        const void *end = memchr(self.buffer.bytes, '\n', self.buffer.length);
        NSUInteger size = end ? (const char *)end - (const char *)self.buffer.bytes : self.buffer.length;
        if (size > FrameLimit) {
            exit(2);
        }
        if (!end) {
            return;
        }
        NSData *line = [self.buffer subdataWithRange:NSMakeRange(0, size)];
        [self.buffer replaceBytesInRange:NSMakeRange(0, size + 1) withBytes:nullptr length:0];
        NSDictionary *command = [NSJSONSerialization JSONObjectWithData:line options:0 error:nil];
        if (![command isKindOfClass:NSDictionary.class] || ![command[@"v"] isEqual:@1]) {
            exit(2);
        }
        if (!self.web && [command[@"op"] isEqual:@"init"]) {
            [self setup:command[@"profile"]];
        } else if (self.web && [command[@"id"] isKindOfClass:NSNumber.class] &&
                   [command[@"args"] isKindOfClass:NSArray.class] && self.waiting.count < 32) {
            if (self.ready) {
                [self execute:command];
            } else {
                [self.waiting addObject:command];
            }
        } else {
            exit(2);
        }
    }
}

- (void)setup:(NSString *)profile {
    if (![profile isKindOfClass:NSString.class]) {
        exit(2);
    }
    WKWebViewConfiguration *config = [WKWebViewConfiguration new];
    // 主页面保持隐藏。只有莱茵发起的登录请求可以通过下方代理打开一个 Apple 窗口。
    config.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    config.preferences.inactiveSchedulingPolicy = WKInactiveSchedulingPolicyNone;
    if (profile.length) {
        NSUUID *identifier = [[NSUUID alloc] initWithUUIDString:profile];
        if (!identifier) {
            exit(2);
        }
        config.websiteDataStore = [WKWebsiteDataStore dataStoreForIdentifier:identifier];
    } else {
        config.websiteDataStore = WKWebsiteDataStore.nonPersistentDataStore;
    }
    [config.userContentController addScriptMessageHandlerWithReply:self
                                                      contentWorld:WKContentWorld.pageWorld
                                                              name:@"rhineMusic"];
    NSRect frame = NSMakeRect(0, 0, 440, 272);
    self.window = [[NSWindow alloc] initWithContentRect:frame
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.title = @"Apple Music";
    self.window.releasedWhenClosed = NO;
    self.window.delegate = self;
    [self.window center];
    self.web = [[WKWebView alloc] initWithFrame:frame configuration:config];
    self.web.navigationDelegate = self;
    self.web.UIDelegate = self;
    self.window.contentView = self.web;
    [self loadPage];
}

- (void)loadPage {
    self.ready = NO;
    self.opening = YES;
    [self.web loadHTMLString:self.html baseURL:[NSURL URLWithString:PageURL]];
}

// WebKit 的 SQLiteStorageArea 会在 500ms 的事务窗口后异步提交 localStorage。
// 登录一旦回报，父进程就可能立即结束宿主。先让存储进程处理写入，再跨过提交窗口
// 查询同一档案。这里只请求存储类型，不读取账号内容。查询本身不是强制刷盘接口。
- (void)finishPersistentLogin:(NSDictionary *)reply {
    WKWebsiteDataStore *store = self.web.configuration.websiteDataStore;
    NSSet *types = [NSSet setWithObject:WKWebsiteDataTypeLocalStorage];
    void (^complete)(NSArray<WKWebsiteDataRecord *> *) = ^(NSArray<WKWebsiteDataRecord *> *) {
      --self->_running;
      self.login = NO;
      if (self.web && !self.loggingOut) {
          writeFrame(reply);
      }
    };
    [store fetchDataRecordsOfTypes:types
                 completionHandler:^(NSArray<WKWebsiteDataRecord *> *) {
                   dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 550 * NSEC_PER_MSEC),
                                  dispatch_get_main_queue(), ^{
                                    [store fetchDataRecordsOfTypes:types completionHandler:complete];
                                  });
                 }];
}

- (void)execute:(NSDictionary *)command {
    ++_running;
    if ([command[@"op"] isEqual:@"logout"]) {
        self.loggingOut = YES;
    }
    if ([command[@"op"] isEqual:@"loginBegin"]) {
        if (self.login) {
            --_running;
            writeFrame(@{@"v" : @1, @"id" : command[@"id"], @"error" : @"CANCELLED"});
            return;
        }
        self.login = YES;
        self.popupOpened = NO;
    }
    // 只传是否持久化，不暴露档案标识。首次登录不等待旧授权。
    NSMutableDictionary *request = [command mutableCopy];
    request[@"restore"] =
        @(self.web.configuration.websiteDataStore.isPersistent && ![command[@"op"] isEqual:@"loginBegin"]);
    // 不拼接 JS。只向受控主文档传结构化命令，登录弹窗不接收业务消息。
    [self.web
        callAsyncJavaScript:@"return await window.rhineMusic.execute(request)"
                  arguments:@{@"request" : request}
                    inFrame:nil
             inContentWorld:WKContentWorld.pageWorld
          completionHandler:^(id value, NSError *error) {
            NSMutableDictionary *reply = [@{@"v" : @1, @"id" : command[@"id"]} mutableCopy];
            if (error || ![value isKindOfClass:NSDictionary.class]) {
                reply[@"error"] = @"HOST";
            } else if ([value[@"error"] isKindOfClass:NSString.class]) {
                reply[@"error"] = safeError(value[@"error"]);
                if (NSNumber *status = webImportStatus(command[@"op"], value[@"status"])) {
                    reply[@"status"] = status;
                }
            } else if ([command[@"op"] isEqual:@"loginBegin"] || [command[@"op"] isEqual:@"account"]) {
                NSDictionary *account = value[@"value"];
                BOOL authorized =
                    [account isKindOfClass:NSDictionary.class] && [account[@"authorized"] isEqual:@YES];
                reply[@"value"] = @{@"authorized" : @(authorized)};
            } else if ([@[ @"playback", @"control", @"logout" ] containsObject:command[@"op"]]) {
                reply[@"value"] = @([value[@"value"] isEqual:@YES]);
            } else {
                reply[@"value"] = value[@"value"] ?: NSNull.null;
            }
            if ([command[@"op"] isEqual:@"loginBegin"]) {
                // 授权调用已结束。保存期间不再接受弹窗，也不把宿主主动关闭当作用户取消。
                self.popupOpened = YES;
                NSWindow *popup = self.popup;
                self.popup = nil;
                [popup close];
                if ([reply[@"value"][@"authorized"] isEqual:@YES] &&
                    self.web.configuration.websiteDataStore.isPersistent) {
                    [self finishPersistentLogin:reply];
                    return;
                }
                self.login = NO;
            }
            --self->_running;
            if ([command[@"op"] isEqual:@"logout"]) {
                WKWebsiteDataStore *store = self.web.configuration.websiteDataStore;
                [store removeDataOfTypes:WKWebsiteDataStore.allWebsiteDataTypes
                           modifiedSince:NSDate.distantPast
                       completionHandler:^{
                         writeFrame(reply);
                       }];
            } else {
                writeFrame(reply, [command[@"op"] isEqual:@"detail"] || [command[@"op"] isEqual:@"discover"]);
            }
          }];
}

- (void)userContentController:(WKUserContentController *)controller
      didReceiveScriptMessage:(WKScriptMessage *)message
                 replyHandler:(void (^)(id, NSString *))reply {
    WKSecurityOrigin *origin = message.frameInfo.securityOrigin;
    NSDictionary *body = message.body;
    if (message.webView != self.web || !message.frameInfo.mainFrame ||
        ![self.web.URL.absoluteString isEqualToString:PageURL] ||
        ![origin.protocol isEqualToString:@"http"] || ![origin.host isEqualToString:@"127.0.0.1"] ||
        origin.port != 18769 || ![body isKindOfClass:NSDictionary.class] || ![body[@"v"] isEqual:@1]) {
        reply(nil, @"denied");
        return;
    }
    NSString *event = body[@"event"];
    if ([event isEqual:@"ready"] && !self.ready) {
        self.ready = YES;
        NSArray *commands = [self.waiting copy];
        [self.waiting removeAllObjects];
        for (NSDictionary *command in commands) {
            [self execute:command];
        }
    } else if ([event isEqual:@"show"] && !self.login) {
        [self.window makeKeyAndOrderFront:nil];
        [NSApp activate];
    } else if ([event isEqual:@"hide"]) {
        [self.window orderOut:nil];
    } else if ([event isEqual:@"renew"] && !self.running && !self.popup && self.ready) {
        [self loadPage];
        if ([body[@"generation"] isKindOfClass:NSNumber.class]) {
            writeFrame(@{@"v" : @1, @"event" : @"renewPaused", @"generation" : body[@"generation"]});
        }
    } else if ([event isEqual:@"revoked"]) {
        writeFrame(@{@"v" : @1, @"event" : @"revoked"});
    } else if ([event isEqual:@"fatal"]) {
        exit(3);
    } else if ([event isEqual:@"state"] && [body[@"state"] isKindOfClass:NSDictionary.class] &&
               [body[@"generation"] isKindOfClass:NSNumber.class] &&
               [body[@"seq"] isKindOfClass:NSNumber.class]) {
        NSDictionary *input = body[@"state"];
        NSMutableDictionary *state = [NSMutableDictionary dictionary];
        for (NSString *key in @[
                 @"playing", @"requested", @"buffering", @"seekable", @"position", @"duration", @"volume",
                 @"ended"
             ]) {
            if ([input[key] isKindOfClass:NSNumber.class]) {
                state[key] = input[key];
            }
        }
        if (input[@"error"] && ![input[@"error"] isEqual:@""]) {
            state[@"error"] = safeError(input[@"error"]);
        }
        if ([body[@"renew"] isEqual:@YES] && [state[@"ended"] isEqual:@YES] && self.ready && !self.running &&
            !self.popup && !self.login) {
            // 在广播自然结束前开始重载。下一首命令排队等待同一 WebKit 档案恢复。
            [self loadPage];
        }
        writeFrame(@{
            @"v" : @1,
            @"event" : @"state",
            @"generation" : body[@"generation"],
            @"seq" : body[@"seq"],
            @"state" : state
        });
    } else {
        reply(@NO, nil);
        return;
    }
    reply(@YES, nil);
}

- (void)webView:(WKWebView *)view
    decidePolicyForNavigationAction:(WKNavigationAction *)action
                    decisionHandler:(void (^)(WKNavigationActionPolicy))decide {
    NSURL *url = action.request.URL;
    BOOL allow = NO;
    if (!action.targetFrame || !action.targetFrame.mainFrame) {
        allow = authorizationURL(url);
    } else if (view == self.web) {
        // 不接受 reload 或再次导航到回环地址，避免加载其他进程提供的同源页面。
        allow = self.opening && [url.absoluteString isEqualToString:PageURL];
        self.opening = NO;
    } else {
        allow = authorizationURL(url);
    }
    decide(allow ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}

- (WKWebView *)webView:(WKWebView *)opener
    createWebViewWithConfiguration:(WKWebViewConfiguration *)config
               forNavigationAction:(WKNavigationAction *)action
                    windowFeatures:(WKWindowFeatures *)features {
    if (!self.login || self.popupOpened || self.popup || opener != self.web ||
        !action.sourceFrame.mainFrame || ![opener.URL.absoluteString isEqualToString:PageURL] ||
        (action.request.URL && !authorizationURL(action.request.URL))) {
        return nil;
    }
    self.popupOpened = YES;
    NSRect frame = NSMakeRect(0, 0, 580, 700);
    self.popup = [[NSWindow alloc]
        initWithContentRect:frame
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    self.popup.releasedWhenClosed = NO;
    self.popup.delegate = self;
    self.popup.title = @"Apple Music 授权";
    // 登录窗属于独立的辅助进程。即使 macOS 未授予激活请求，也应显示在主窗口上方。
    self.popup.level = NSFloatingWindowLevel;
    self.popup.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace |
                                    NSWindowCollectionBehaviorFullScreenAuxiliary |
                                    NSWindowCollectionBehaviorCanJoinAllApplications;
    WKWebView *child = [[WKWebView alloc] initWithFrame:frame configuration:config];
    child.navigationDelegate = self;
    child.UIDelegate = self;
    self.popup.contentView = child;
    [self.popup center];
    [NSApp activate];
    [self.popup makeKeyAndOrderFront:nil];
    [self.popup makeFirstResponder:child];
    [self.popup orderFrontRegardless];
    return child;
}

- (void)webViewDidClose:(WKWebView *)view {
    if (view == self.popup.contentView) {
        [self.popup close];
    }
}

- (BOOL)windowShouldClose:(NSWindow *)window {
    if (window == self.window) {
        [self.web evaluateJavaScript:@"window.rhineMusic.cancel()" completionHandler:nil];
        [self.window orderOut:nil];
        return NO;
    }
    return YES;
}

- (void)windowWillClose:(NSNotification *)note {
    if (note.object == self.popup) {
        self.popup = nil;
        if (self.login && !self.loggingOut) {
            [self.web evaluateJavaScript:@"window.rhineMusic.popupClosed()" completionHandler:nil];
        }
    }
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)view {
    if (view == self.web) {
        exit(3);
    }
    [self.popup close];
}

- (void)webView:(WKWebView *)view
    didFailProvisionalNavigation:(WKNavigation *)navigation
                       withError:(NSError *)error {
    if (view == self.web && !self.ready) {
        exit(3);
    }
}

@end

int main() {
    @autoreleasepool {
        signal(SIGPIPE, SIG_IGN);
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        WebMusicHost *host = [WebMusicHost new];
        NSApp.delegate = host;
        [NSApp run];
        return 0;
    }
}
