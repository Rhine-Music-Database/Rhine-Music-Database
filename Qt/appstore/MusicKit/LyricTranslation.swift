import Foundation
import NaturalLanguage
import SwiftUI
import Translation
#if os(iOS)
import UIKit
#elseif os(macOS)
import AppKit
#endif

@MainActor
enum LyricTranslation {
    static func translate(_ lines: [Object]) async -> [String: String] {
        guard #available(macOS 15, *) else { return [:] }
        return await translateInstalled(lines)
    }

    @available(macOS 15, *)
    private static func translateInstalled(_ lines: [Object]) async -> [String: String] {
        let missing = lines.indices.filter {
            lines[$0].text("translation").isEmpty && !lines[$0].text("text").isEmpty
        }
        guard !missing.isEmpty, missing.count <= 1000 else { return [:] }
        let sample = missing.prefix(32).map { lines[$0].text("text") }.joined(separator: "\n")
        guard let language = NLLanguageRecognizer.dominantLanguage(for: sample),
            !language.rawValue.hasPrefix("zh"), language != .undetermined else { return [:] }
        let source = Locale.Language(identifier: language.rawValue)
        let target = Locale.Language(identifier: "zh-Hans")
        guard await LanguageAvailability().status(from: source, to: target) == .installed,
            !Task.isCancelled else { return [:] }
        let requests = missing.map {
            TranslationSession.Request(sourceText: lines[$0].text("text"), clientIdentifier: String($0))
        }
        if #available(iOS 26, macOS 26, *) {
            let session = TranslationSession(installedSource: source, target: target)
            return await run(session, requests)
        }
#if os(iOS)
        guard let scene = UIApplication.shared.connectedScenes.compactMap({ $0 as? UIWindowScene })
            .first(where: { $0.activationState == .foregroundActive }),
            let root = scene.keyWindow?.rootViewController else { return [:] }
#elseif os(macOS)
        // 应用切到后台或仅显示悬浮歌词时 mainWindow 可能为空，回退到任意已有内容视图的窗口。
        guard let root = (NSApp.mainWindow ?? NSApp.keyWindow
            ?? NSApp.windows.first(where: { $0.contentView != nil }))?.contentView else {
            return [:]
        }
#endif
        let (stream, continuation) = AsyncStream<[String: String]>.makeStream()
        let view = Color.clear.translationTask(source: source, target: target) { session in
            continuation.yield(await run(session, requests))
            continuation.finish()
        }
#if os(iOS)
        let host = UIHostingController(rootView: view)
        root.addChild(host)
        host.view.frame = CGRect(x: 0, y: 0, width: 1, height: 1)
        host.view.isUserInteractionEnabled = false
        host.view.backgroundColor = .clear
        root.view.addSubview(host.view)
        host.didMove(toParent: root)
#elseif os(macOS)
        let host = NSHostingView(rootView: view.allowsHitTesting(false))
        host.frame = NSRect(x: 0, y: 0, width: 1, height: 1)
        root.addSubview(host)
#endif
        let timeout = Task {
            try await Task.sleep(for: .seconds(30))
            continuation.finish()
        }
        defer {
            timeout.cancel()
#if os(iOS)
            host.willMove(toParent: nil)
            host.view.removeFromSuperview()
            host.removeFromParent()
#elseif os(macOS)
            host.removeFromSuperview()
#endif
        }
        for await result in stream { return result }
        return [:]
    }

    @available(macOS 15, *)
    private static func run(_ session: TranslationSession, _ requests: [TranslationSession.Request]) async
        -> [String: String] {
        var result = [String: String]()
        for i in stride(from: 0, to: requests.count, by: 32) {
            let batch = Array(requests[i...].prefix(32))
            guard !Task.isCancelled, let output = try? await session.translations(from: batch) else { break }
            for response in output {
                if let key = response.clientIdentifier, response.targetText != response.sourceText {
                    result[key] = response.targetText
                }
            }
        }
        return result
    }
}
