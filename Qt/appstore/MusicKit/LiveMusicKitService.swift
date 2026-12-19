import Foundation
import MusicKit
import Combine
import SwiftUI
import UIKit

@MainActor
final class LiveMusicKitService: MusicServiceProtocol {
    var authorized: Bool { MusicAuthorization.currentStatus == .authorized }
    var changed: (() -> Void)?
    private var observers = Set<AnyCancellable>()
    private var queueObserver: AnyCancellable?

    private func observePlayer() {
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
        if op == "lyrics", let track = args.first as? Object { return try await LyricSources.load(track) }
        if op == "translateLyrics", let lines = args.first as? [Object] {
            return await LyricTranslation.translate(lines)
        }
        return try await Catalog.perform(op, args)
#endif
    }

    func control(_ action: String, _ value: Double) {
        switch action {
        case "settings":
            if let url = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(url) }
#if !USE_MUSICKIT_LOCAL
        case "offer":
            Task {
                guard authorized, let status = try? await MusicSubscription.current,
                    !status.canPlayCatalogContent, status.canBecomeSubscriber,
                    let root = UIApplication.shared.connectedScenes.compactMap({ $0 as? UIWindowScene })
                        .first(where: { $0.activationState == .foregroundActive })?.keyWindow?.rootViewController,
                    root.presentedViewController == nil else { return }
                root.present(UIHostingController(rootView: SubscriptionView()), animated: true)
            }
#endif
        case "stop":
            queueObserver = nil
            observers.removeAll()
            Playback.shared.control(action, value)
        default: Playback.shared.control(action, value)
        }
    }
    func setUpcoming(_ id: String) { Playback.shared.setUpcoming(id) }
    func state() -> Object { Playback.shared.state() }
}

#if !USE_MUSICKIT_LOCAL
private struct SubscriptionView: View {
    @Environment(\.dismiss) private var dismiss
    @State private var show = false
    @State private var error = ""
    var body: some View {
        VStack(spacing: 24) {
            Button("查看 Apple Music 订阅方案") { show = true }
            if !error.isEmpty { Text(error) }
            Button("关闭") { dismiss() }
        }.musicSubscriptionOffer(isPresented: $show) { failure in
            if let failure { error = failure.localizedDescription }
        }
    }
}
#endif
