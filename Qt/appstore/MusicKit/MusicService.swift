import Foundation

@MainActor
protocol MusicServiceProtocol: AnyObject {
    var authorized: Bool { get }
    var changed: (() -> Void)? { get set }
    func perform(_ operation: String, _ arguments: [Any]) async throws -> Any
    func setQueue(_ tracks: [QueueTrack], mode: String)
    func control(_ action: String, _ value: Double)
    func state() -> Object
}
