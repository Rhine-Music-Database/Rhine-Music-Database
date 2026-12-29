import Foundation
import MusicKit
import Combine
import SwiftUI
#if os(iOS)
import UIKit
#elseif os(macOS)
import AppKit
#endif

#if os(macOS)
@_cdecl("rhineMusicAuthorizationStatus")
func authorizationStatus() -> Int32 {
    switch MusicAuthorization.currentStatus {
    case .restricted: return 1
    case .denied: return 2
    case .authorized: return 3
    default: return 0
    }
}
#endif

@MainActor
final class LiveMusicKitService: MusicServiceProtocol {
    var authorized: Bool { MusicAuthorization.currentStatus == .authorized }
    var changed: (() -> Void)?
#if !USE_MUSICKIT_LOCAL
    var netease = NeteaseSong()
    var subscriptionChanged: (() -> Void)?
    var libraryChanged: (() -> Void)?
#endif
    private var observers = Set<AnyCancellable>()
    private var queueObserver: AnyCancellable?

    init() {
#if !USE_MUSICKIT_LOCAL
        if ProcessInfo.processInfo.environment["RHINE_MUSIC_DIAG"] == "1" {
            Task { await Self.diagnose() }
        }
#endif
    }

#if !USE_MUSICKIT_LOCAL
    private static func diagnose() async {
        func report(_ step: String, _ error: Error) {
            var cause: NSError? = error as NSError
            for _ in 0..<4 {
                guard let e = cause else { break }
                print("[MusicDiag] \(step) ERROR \(e.domain) code=\(e.code) type=\(type(of: error))")
                cause = e.userInfo[NSUnderlyingErrorKey] as? NSError
            }
        }
        print("[MusicDiag] auth", MusicAuthorization.currentStatus)
        do {
            let sub = try await MusicSubscription.current
            print("[MusicDiag] sub canPlay=\(sub.canPlayCatalogContent) cloud=\(sub.hasCloudLibraryEnabled)")
        } catch { report("sub", error) }
        let provider = MusicDataRequest.tokenProvider
        do {
            let dev = try await provider.developerToken(options: .ignoreCache)
            print("[MusicDiag] devToken OK len", dev.count)
            do {
                let user = try await provider.userToken(for: dev, options: .ignoreCache)
                print("[MusicDiag] userToken OK len", user.count)
            } catch { report("userToken", error) }
        } catch { report("devToken", error) }
        do {
            var request = MusicCatalogSearchRequest(term: "Taylor Swift", types: [Song.self])
            request.limit = 1
            let response = try await request.response()
            print("[MusicDiag] native search OK songs", response.songs.count)
        } catch { report("native search", error) }
        do {
            let country = try await MusicDataRequest.currentCountryCode
            print("[MusicDiag] storefront OK")
            let data = try await Catalog.fetch("/v1/catalog/\(country)/search",
                ["term": "Taylor Swift", "types": "songs", "limit": "1"])
            print("[MusicDiag] Catalog.fetch OK results", data["results"] != nil)
        } catch { report("storefront/catalog", error) }
        do {
            _ = try await Catalog.fetch("/v1/me/library/songs", ["limit": "1"])
            print("[MusicDiag] library OK")
        } catch { report("library", error) }
        print("[MusicDiag] done")
    }
#endif

    private func observePlayer() {
        Playback.shared.onStateChanged = { [weak self] in
            self?.changed?()
        }
        let player = ApplicationMusicPlayer.shared
        if observers.isEmpty {
            player.state.objectWillChange.receive(on: DispatchQueue.main).sink { [weak self] _ in
                self?.changed?()
            }.store(in: &observers)
        }
        queueObserver = player.queue.objectWillChange.receive(on: DispatchQueue.main).sink { [weak self] _ in
            self?.changed?()
        }
    }

    func perform(_ op: String, _ args: [Any]) async throws -> Any {
        if op == "loginBegin" {
            var permission = MusicAuthorization.currentStatus
            if permission == .notDetermined { permission = await MusicAuthorization.request() }
            switch permission {
            case .authorized: return true
            case .denied: throw MusicFailure.message("访问被拒绝，请在系统设置中允许媒体与 Apple Music。")
            case .restricted: throw MusicFailure.message("设备限制了媒体访问，请检查屏幕使用时间或设备管理。")
            case .notDetermined: throw MusicFailure.message("尚未完成授权，请重试。")
            @unknown default: throw MusicFailure.authorization
            }
        }
        guard authorized else { throw MusicFailure.authorization }
        if op == "playback" {
            guard args.count == 4, let track = args.first as? Object, track.text("provider") == "apple",
                track.text("kind") == "song" else { throw MusicFailure.invalid }
            try await Playback.shared.load(track, position: args[1] as? Double ?? 0,
                paused: args[2] as? Bool ?? false, crossfade: args[3] as? Bool ?? false)
            observePlayer()
            return ["qualityId": "system"]
        }
#if USE_MUSICKIT_LOCAL
        return try await LocalLibrary.perform(op, args)
#else
        if let track = args.first as? Object {
            switch op {
            case "lyrics":
                let source = args.dropFirst().first as? String ?? "auto"
                let refresh = args.dropFirst(2).first as? Bool ?? false
                return try await LyricSources.load(track, source: source, netease: netease, refresh: refresh)
            case "wiki": return try await netease.wiki(track)
            case "comments", "commentReplies": return try await netease.comments(args, replies: op == "commentReplies")
            default: break
            }
        }
        if op == "translateLyrics", let lines = args.first as? [Object] {
            return await LyricTranslation.translate(lines)
        }
        return try await Catalog.perform(op, args)
#endif
    }

    func control(_ action: String, _ value: Double) {
        switch action {
#if !USE_MUSICKIT_LOCAL
        case "clearLyricMatches":
            Task { [netease] in await netease.clearMatches() }
#endif
        case "settings":
#if os(iOS)
            if let url = URL(string: UIApplication.openSettingsURLString) {
                UIApplication.shared.open(url)
            }
#elseif os(macOS)
            if let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Media") {
                NSWorkspace.shared.open(url)
            }
#endif
#if !USE_MUSICKIT_LOCAL
        case "offer":
            Task {
                guard authorized, let status = try? await MusicSubscription.current,
                    !status.canPlayCatalogContent, status.canBecomeSubscriber else {
                    subscriptionChanged?()
                    return
                }
#if os(iOS)
                guard let root = UIApplication.shared.connectedScenes.compactMap({ $0 as? UIWindowScene })
                        .first(where: { $0.activationState == .foregroundActive })?.keyWindow?.rootViewController,
                    root.presentedViewController == nil else { return }
                let view = SubscriptionView(refresh: subscriptionChanged ?? {})
                root.present(UIHostingController(rootView: view), animated: true)
#elseif os(macOS)
                if let url = URL(string: "https://music.apple.com/subscribe") {
                    NSWorkspace.shared.open(url)
                }
#endif
            }
#endif
        case "stop":
            queueObserver = nil
            observers.removeAll()
            Playback.shared.control(action, value)
        default: Playback.shared.control(action, value)
        }
    }
    func setQueue(_ tracks: [QueueTrack], mode: String) { Playback.shared.setQueue(tracks, mode: mode) }
    func state() -> Object { Playback.shared.state() }
}

#if os(iOS) && !USE_MUSICKIT_LOCAL
private struct SubscriptionView: View {
    @Environment(\.dismiss) private var dismiss
    let refresh: () -> Void
    @State private var started = false
    @State private var show = false
    @State private var failed = false
    var body: some View {
        VStack(spacing: 24) {
            if failed {
                Text("暂时无法载入 Apple Music 订阅方案。")
                Button("重试") { failed = false; show = true }
            } else {
                ProgressView("正在载入 Apple Music 订阅方案…")
            }
            Button("关闭") { dismiss() }
        }
        .onAppear {
            guard !started else { return }
            started = true
            show = true
        }
        .musicSubscriptionOffer(isPresented: $show) { failure in
            if failure != nil {
                failed = true
                show = false
            }
        }
        .onChange(of: show) { _, presented in
            if !presented && !failed { dismiss() }
        }
        .onDisappear { refresh() }
    }
}
#endif
