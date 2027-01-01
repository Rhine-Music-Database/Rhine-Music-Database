#pragma once
#import <Foundation/Foundation.h>

// dataWithJSONObject 已在编码时校验所有成员。大歌单无需再预先遍历一次。
// 对非 JSON 类型、非有限数值和过深的嵌套，宿主必须拒绝整个消息。
inline NSData *encodeWebMusicFrame(NSDictionary *frame) {
    @try {
        return [NSJSONSerialization dataWithJSONObject:frame options:0 error:nil];
    } @catch (NSException *) {
        return nil;
    }
}

// 导入命令和去重读取只保留已知的 HTTP 状态。错误正文、请求和账号字段不进入 IPC。
inline NSNumber *webImportStatus(NSString *operation, id value) {
    if (![value isKindOfClass:NSNumber.class]) {
        return nil;
    }
    if ([operation isEqual:@"importTracks"]) {
        return [@[ @400, @401, @403, @404, @422, @429, @500, @502, @503 ] containsObject:value] ? value : nil;
    }
    if ([operation isEqual:@"likedState"]) {
        return [@[ @401, @403, @429, @500, @502, @503 ] containsObject:value] ? value : nil;
    }
    const bool read = [@[ @"userPlaylists", @"detail" ] containsObject:operation];
    return read && ([value isEqual:@401] || [value isEqual:@403]) ? value : nil;
}
