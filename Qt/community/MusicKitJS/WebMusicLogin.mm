#import <AppKit/AppKit.h>
#include "WebMusic.h"

// 只有前台主程序能交接焦点。登录助手可能尚未启动，按同一应用包内的标识授权它随后激活。
void WebMusic::prepareLoginWindow() {
    if (!NSApp.isActive) {
        return;
    }
    NSURL *url =
        [NSBundle.mainBundle.bundleURL URLByAppendingPathComponent:@"Contents/Helpers/RhineMusicWebHost.app"];
    NSString *identifier = [NSBundle bundleWithURL:url].bundleIdentifier;
    if (identifier.length) {
        [NSApp yieldActivationToApplicationWithBundleIdentifier:identifier];
    }
}
