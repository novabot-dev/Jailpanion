import CryptoKit
import Foundation

extension Notification.Name {
    static let jailpanionUPnPMappingFailed = Notification.Name("jailpanion.upnp.mappingFailed")
}

enum BridgeMode: String, Codable, CaseIterable, Identifiable {
    case botRelay = "BotRelayBridge"
    case experimentalDaveVoice = "ExperimentalDaveVoiceBridge"
    var id: String { rawValue }

    var summary: String {
        switch self {
        case .botRelay:
            return "Webhook / bot relay for presence and DM text forwarding."
        case .experimentalDaveVoice:
            return "Isolated DAVE/MLS-compatible voice framing and gateway DM / call-state sync."
        }
    }
}

enum SocialBridgePolicy {
    static let tosRiskNotice = """
    External chat and voice bridges are optional and OFF by default. Jailpanion makes zero \
    external requests until you explicitly enable a bridge. Connecting a third-party messaging \
    or voice service may violate that service's Terms of Service and can put your account at \
    risk (including suspension or loss of access). Use only services you are authorized to use, \
    and review their terms before enabling. Direct messages shown here are limited to 1:1 DMs \
    and group DMs; servers/guilds, channel lists, forums, and announcements are excluded.
    """
}

protocol SocialBridge: Sendable {
    var mode: BridgeMode { get }
    var isEnabled: Bool { get }
    var endpoint: String { get }
    func health() -> SocialHealth
    func sendPresence(_ payload: [String: Any]) async -> Result<Data, Error>
    func sendDMText(threadID: String, body: String) async -> Result<Data, Error>
    func syncDMs() async -> Result<Data, Error>
}

enum SocialBridgeError: LocalizedError {
    case disabled
    case missingEndpoint
    case invalidEndpoint

    var errorDescription: String? {
        switch self {
        case .disabled: return "Social bridge is OFF; no external requests were made."
        case .missingEndpoint: return "Enter a bridge endpoint before enabling."
        case .invalidEndpoint: return "Enter a valid https:// bridge endpoint."
        }
    }
}

/// Shared HTTP transport: no request is constructed when the bridge is OFF.
final class BridgeHTTPTransport: Sendable {
    let mode: BridgeMode
    let endpoint: String
    let token: String
    let isEnabled: Bool

    init(mode: BridgeMode, endpoint: String, token: String, isEnabled: Bool) {
        self.mode = mode
        self.endpoint = endpoint
        self.token = token
        self.isEnabled = isEnabled
    }

    func post(path: String, body: Data) async -> Result<Data, Error> {
        guard isEnabled else { return .failure(SocialBridgeError.disabled) }
        guard !endpoint.isEmpty else { return .failure(SocialBridgeError.missingEndpoint) }
        guard let base = URL(string: endpoint),
              let scheme = base.scheme, scheme == "https" || scheme == "http" else {
            return .failure(SocialBridgeError.invalidEndpoint)
        }
        let url = base.appendingPathComponent(path)
        let timestamp = String(Int64(Date().timeIntervalSince1970))
        let signature = HMACSigner.sign(token: token, method: "POST",
                                        path: path, timestamp: timestamp, body: body)
        var request = URLRequest(url: url)
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        request.setValue(timestamp, forHTTPHeaderField: HMACSigner.timestampHeader)
        request.setValue(signature, forHTTPHeaderField: HMACSigner.signatureHeader)
        request.httpBody = body
        do {
            let (data, response) = try await URLSession.shared.data(for: request)
            if let http = response as? HTTPURLResponse, !(200..<300).contains(http.statusCode) {
                return .failure(NSError(domain: "JailpanionBridge", code: http.statusCode,
                                        userInfo: [NSLocalizedDescriptionKey: "HTTP \(http.statusCode)"]))
            }
            return .success(data)
        } catch {
            return .failure(error)
        }
    }
}

final class BotRelayBridge: SocialBridge, Sendable {
    let mode: BridgeMode = .botRelay
    let isEnabled: Bool
    let endpoint: String
    private let transport: BridgeHTTPTransport

    init(endpoint: String, token: String, enabled: Bool) {
        self.isEnabled = enabled
        self.endpoint = endpoint
        self.transport = BridgeHTTPTransport(mode: mode, endpoint: endpoint,
                                             token: token, isEnabled: enabled)
    }

    func health() -> SocialHealth {
        SocialHealth(bridge: mode.rawValue, enabled: isEnabled,
                     endpointConfigured: !endpoint.isEmpty, transport: "webhook_bot_relay")
    }

    func sendPresence(_ payload: [String: Any]) async -> Result<Data, Error> {
        let data = (try? JSONSerialization.data(withJSONObject: payload)) ?? Data("{}".utf8)
        return await transport.post(path: "/v1/relay/presence", body: data)
    }

    func sendDMText(threadID: String, body: String) async -> Result<Data, Error> {
        let payload = ["thread_id": threadID, "body": body]
        let data = (try? JSONSerialization.data(withJSONObject: payload)) ?? Data()
        return await transport.post(path: "/v1/relay/dm", body: data)
    }

    func syncDMs() async -> Result<Data, Error> {
        await transport.post(path: "/v1/relay/dms", body: Data("{}".utf8))
    }
}

protocol JPDaveVoiceTransformHook: Sendable {
    func transform(_ pcmFrame: Data) -> Data
}

protocol JPCallKitRoutingHook: Sendable {
    func routeCall(threadID: String, state: String)
}

protocol JPAudioSessionRoutingHook: Sendable {
    func configureVoiceSession()
}

/// Isolated C++/Swift adapter targeting DAVE/MLS-compatible voice framing,
/// transform hooks, and gateway DM & call-state sync.
final class ExperimentalDaveVoiceBridge: SocialBridge, Sendable {
    struct FrameHeader: Equatable {
        var version: UInt8 = 1
        var flags: UInt8 = 0
        var mlsEpoch: UInt32 = 0
        var frameCounter: UInt32 = 0
    }

    let mode: BridgeMode = .experimentalDaveVoice
    let isEnabled: Bool
    let endpoint: String
    private let transport: BridgeHTTPTransport
    let transformHook: (any JPDaveVoiceTransformHook)?
    let callKitHook: (any JPCallKitRoutingHook)?
    let audioSessionHook: (any JPAudioSessionRoutingHook)?

    init(endpoint: String, token: String, enabled: Bool) {
        self.isEnabled = enabled
        self.endpoint = endpoint
        self.transport = BridgeHTTPTransport(mode: mode, endpoint: endpoint,
                                             token: token, isEnabled: enabled)
        self.transformHook = nil
        self.callKitHook = nil
        self.audioSessionHook = nil
    }

    func health() -> SocialHealth {
        SocialHealth(bridge: mode.rawValue, enabled: isEnabled,
                     endpointConfigured: !endpoint.isEmpty,
                     voiceFrame: "DAVE/MLS-compatible transform hooks",
                     transformHookInstalled: transformHook != nil)
    }

    /// Frame layout: 'JPDV'(4) | version(1) | flags(1) | mls_epoch(4 BE)
    /// | frame_counter(4 BE) | payload_len(2 BE) | payload
    static func encodeFrame(_ header: FrameHeader, payload: Data) -> Data {
        var frame = Data("JPDV".utf8)
        frame.append(header.version)
        frame.append(header.flags)
        frame.append(contentsOf: toBigEndianBytes(header.mlsEpoch))
        frame.append(contentsOf: toBigEndianBytes(header.frameCounter))
        let length = min(UInt16.max, UInt16(payload.count))
        frame.append(UInt8(length >> 8))
        frame.append(UInt8(length & 0xFF))
        frame.append(payload.prefix(Int(length)))
        return frame
    }

    static func decodeFrame(_ frame: Data) -> (FrameHeader, Data)? {
        guard frame.count >= 16, String(data: frame.prefix(4), encoding: .ascii) == "JPDV" else {
            return nil
        }
        let header = FrameHeader(version: frame[4], flags: frame[5],
                                 mlsEpoch: fromBigEndianBytes(frame[6..<10]),
                                 frameCounter: fromBigEndianBytes(frame[10..<14]))
        let length = Int(frame[14]) << 8 | Int(frame[15])
        guard frame.count >= 16 + length else { return nil }
        return (header, frame[16..<(16 + length)])
    }

    private static func toBigEndianBytes(_ value: UInt32) -> [UInt8] {
        [UInt8((value >> 24) & 0xFF), UInt8((value >> 16) & 0xFF),
         UInt8((value >> 8) & 0xFF), UInt8(value & 0xFF)]
    }

    private static func fromBigEndianBytes(_ bytes: Data.SubSequence) -> UInt32 {
        var v: UInt32 = 0
        for byte in bytes { v = (v << 8) | UInt32(byte) }
        return v
    }

    func transformPCMFrame(_ pcmFrame: Data, header: FrameHeader) -> Data {
        let transformed = transformHook?.transform(pcmFrame) ?? pcmFrame
        return Self.encodeFrame(header, payload: transformed)
    }

    func syncCallState(threadID: String, state: String) {
        callKitHook?.routeCall(threadID: threadID, state: state)
    }

    func prepareAudioSession() {
        audioSessionHook?.configureVoiceSession()
    }

    func sendPresence(_ payload: [String: Any]) async -> Result<Data, Error> {
        let data = (try? JSONSerialization.data(withJSONObject: payload)) ?? Data("{}".utf8)
        return await transport.post(path: "/v1/voice/presence", body: data)
    }

    func sendDMText(threadID: String, body: String) async -> Result<Data, Error> {
        let payload = ["thread_id": threadID, "body": body]
        let data = (try? JSONSerialization.data(withJSONObject: payload)) ?? Data()
        return await transport.post(path: "/v1/voice/dm", body: data)
    }

    func syncDMs() async -> Result<Data, Error> {
        await transport.post(path: "/v1/voice/dms", body: Data("{}".utf8))
    }
}

enum SocialBridgeFactory {
    /// Returns nil while disabled: zero external requests until toggled ON.
    static func make(mode: BridgeMode, endpoint: String, token: String,
                     enabled: Bool) -> (any SocialBridge)? {
        guard enabled else { return nil }
        switch mode {
        case .botRelay:
            return BotRelayBridge(endpoint: endpoint, token: token, enabled: true)
        case .experimentalDaveVoice:
            return ExperimentalDaveVoiceBridge(endpoint: endpoint, token: token, enabled: true)
        }
    }
}
