#import "Loopback.h"

// The developer token can be scoped to this exact origin. Never fall back to a
// different port or navigate if another process already owns the address.
#define LAB_PORT "18769"
NSString *const LabOrigin = @"http://127.0.0.1:" LAB_PORT;

// Only immutable application assets. No API, request bodies, file paths or tokens.
static NSData *responseFor(NSString *header) {
    NSArray<NSString *> *lines = [header componentsSeparatedByString:@"\r\n"];
    NSArray<NSString *> *request = [lines.firstObject componentsSeparatedByString:@" "];
    NSDictionary *types = @{
        @"/": @"text/html",
        @"/style.css": @"text/css",
        @"/kit.mjs": @"text/javascript",
        @"/sdk.mjs": @"text/javascript",
        @"/lab.mjs": @"text/javascript",
    };
    BOOL valid = request.count == 3 && [request[0] isEqualToString:@"GET"] &&
                 [request[2] isEqualToString:@"HTTP/1.1"];
    int hosts = 0;
    for (NSString *line in lines) {
        if ([line.lowercaseString hasPrefix:@"host:"]) {
            hosts++;
            NSString *host = [[line substringFromIndex:5]
                stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            valid &= [host isEqualToString:@"127.0.0.1:" LAB_PORT];
        }
    }
    NSString *path = valid && hosts == 1 ? request[1] : @"";
    NSString *mime = types[path];
    NSData *data = nil;
    if (mime) {
        NSString *name = [path isEqualToString:@"/"] ? @"index.html" : [path substringFromIndex:1];
        NSURL *url = [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:name];
        data = [NSData dataWithContentsOfURL:url];
    }
    NSString *headers = [NSString stringWithFormat:
        @"HTTP/1.1 %@\r\nContent-Type: %@; charset=utf-8\r\nContent-Length: %lu\r\n"
         "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
         "Referrer-Policy: strict-origin\r\nX-Frame-Options: DENY\r\n"
         "Content-Security-Policy: default-src 'none'; base-uri 'none'; frame-ancestors 'none'; "
         "script-src 'self' https://js-cdn.music.apple.com; style-src 'self' 'unsafe-inline'; "
         "frame-src https://*.apple.com https://*.apple.com.cn; img-src 'self' data: blob: https:; "
         "font-src 'self' https://*.apple.com; connect-src https:; media-src https: blob:; "
         "worker-src 'self' blob: https://js-cdn.music.apple.com; form-action 'none'\r\n"
         "Connection: close\r\n\r\n",
        data ? @"200 OK" : @"404 Not Found", mime ?: @"text/plain", (unsigned long)data.length];
    NSMutableData *response = [[headers dataUsingEncoding:NSUTF8StringEncoding] mutableCopy];
    if (data) [response appendData:data];
    return response;
}

static void readHeader(nw_connection_t connection, NSMutableData *buffer) {
    nw_connection_receive(connection, 1, 8192, ^(dispatch_data_t chunk, nw_content_context_t context,
                                                bool complete, nw_error_t error) {
        (void)context;
        if (chunk) [buffer appendData:(NSData *)chunk];
        if (error || buffer.length > 8192) {
            nw_connection_cancel(connection);
            return;
        }
        NSData *end = [@"\r\n\r\n" dataUsingEncoding:NSASCIIStringEncoding];
        NSRange marker = [buffer rangeOfData:end options:0 range:NSMakeRange(0, buffer.length)];
        if (marker.location == NSNotFound) {
            if (complete) nw_connection_cancel(connection);
            else readHeader(connection, buffer);
            return;
        }
        NSString *header = [[NSString alloc] initWithBytes:buffer.bytes length:marker.location
                                                  encoding:NSISOLatin1StringEncoding];
        NSData *out = responseFor(header);
        dispatch_data_t packet = dispatch_data_create(out.bytes, out.length, nil, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
        nw_connection_send(connection, packet, NW_CONNECTION_FINAL_MESSAGE_CONTEXT, true, ^(nw_error_t sendError) {
            (void)sendError;
            nw_connection_cancel(connection);
        });
    });
}

nw_listener_t StartLabServer(void (^ready)(BOOL)) {
    nw_parameters_t parameters = nw_parameters_create_secure_tcp(NW_PARAMETERS_DISABLE_PROTOCOL,
                                                                  NW_PARAMETERS_DEFAULT_CONFIGURATION);
    nw_parameters_set_local_endpoint(parameters, nw_endpoint_create_host("127.0.0.1", LAB_PORT));
    nw_listener_t listener = nw_listener_create(parameters);
    if (!listener) {
        ready(NO);
        return nil;
    }
    dispatch_queue_t queue = dispatch_queue_create("local.rhine.musiclab.assets", DISPATCH_QUEUE_SERIAL);
    nw_listener_set_queue(listener, queue);
    nw_listener_set_state_changed_handler(listener, ^(nw_listener_state_t state, nw_error_t error) {
        (void)error;
        if (state == nw_listener_state_ready || state == nw_listener_state_failed) {
            dispatch_async(dispatch_get_main_queue(), ^{ ready(state == nw_listener_state_ready); });
        }
    });
    nw_listener_set_new_connection_handler(listener, ^(nw_connection_t connection) {
        nw_connection_set_queue(connection, queue);
        nw_connection_start(connection);
        readHeader(connection, NSMutableData.data);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), queue, ^{
            nw_connection_cancel(connection);
        });
    });
    nw_listener_start(listener);
    return listener;
}
