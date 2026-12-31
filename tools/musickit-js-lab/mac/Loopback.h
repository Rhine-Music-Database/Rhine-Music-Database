#import <Foundation/Foundation.h>
#import <Network/Network.h>

extern NSString *const LabOrigin;
nw_listener_t StartLabServer(void (^ready)(BOOL success));
