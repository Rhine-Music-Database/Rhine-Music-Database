#import "../WebMusicFrame.h"
#include <cmath>

// 使用宿主实际编码入口，确认失败不会写出半条记录或改变字段类型。
bool checkWebMusicFrames() {
    @autoreleasepool {
        for (NSNumber *status in @[ @400, @401, @403, @404, @422, @429, @500, @502, @503 ]) {
            if (![webImportStatus(@"importTracks", status) isEqual:status] ||
                webImportStatus(@"account", status)) {
                return false;
            }
        }
        for (NSString *read in @[ @"likedState", @"userPlaylists", @"detail" ]) {
            if (!webImportStatus(read, @401) || !webImportStatus(read, @403) || webImportStatus(read, @422)) {
                return false;
            }
            for (NSNumber *status in @[ @429, @500, @502, @503 ]) {
                const bool retry = [read isEqual:@"likedState"];
                if ([webImportStatus(read, status) isEqual:status] != retry) {
                    return false;
                }
            }
        }
        for (id invalid in @[ @"401", @200, @418, @403.5, NSNull.null ]) {
            if (webImportStatus(@"importTracks", invalid)) {
                return false;
            }
        }
        NSDictionary *song = @{@"id" : @"9001", @"title" : @"夜航 🎵", @"duration" : @180000};
        NSMutableArray *rows = [NSMutableArray array];
        for (int i = 0; i < 10000; ++i) {
            [rows addObject:song];
        }
        NSDictionary *frame = @{@"v" : @1, @"id" : @25, @"value" : @[ song, rows, @YES, NSNull.null ]};
        NSData *encoded = encodeWebMusicFrame(frame);
        if (!encoded || ![[NSJSONSerialization JSONObjectWithData:encoded options:0
                                                            error:nil] isEqual:frame]) {
            return false;
        }
        for (id bad in @[ NSDate.date, NSData.data, @(NAN), @(INFINITY), @{@4 : @"invalid key"} ]) {
            if (encodeWebMusicFrame(@{@"v" : @1, @"id" : @25, @"value" : @[ song, bad ]})) {
                return false;
            }
        }
        return true;
    }
}
