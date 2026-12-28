import Foundation
import NaturalLanguage
import SwiftUI
import Translation
import UIKit

@MainActor
enum LyricTranslation {
    static func translate(_ lines: [Object]) async -> [String: String] {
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
        if #available(iOS 26, *) {
            let session = TranslationSession(installedSource: source, target: target)
            return await run(session, requests)
        }
        // On iOS 18 the session is scoped to a SwiftUI view's translationTask.
        guard let scene = UIApplication.shared.connectedScenes.compactMap({ $0 as? UIWindowScene })
            .first(where: { $0.activationState == .foregroundActive }),
            let root = scene.keyWindow?.rootViewController else { return [:] }
        let (stream, continuation) = AsyncStream<[String: String]>.makeStream()
        let view = Color.clear.translationTask(source: source, target: target) { session in
            continuation.yield(await run(session, requests))
            continuation.finish()
        }
        let host = UIHostingController(rootView: view)
        root.addChild(host)
        host.view.frame = CGRect(x: 0, y: 0, width: 1, height: 1)
        host.view.isUserInteractionEnabled = false
        host.view.backgroundColor = .clear
        root.view.addSubview(host.view)
        host.didMove(toParent: root)
        let timeout = Task {
            try await Task.sleep(for: .seconds(30))
            continuation.finish()
        }
        defer {
            timeout.cancel()
            host.willMove(toParent: nil)
            host.view.removeFromSuperview()
            host.removeFromParent()
        }
        for await result in stream { return result }
        return [:]
    }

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
