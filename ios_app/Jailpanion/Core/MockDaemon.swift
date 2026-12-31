import Foundation

enum MockScenario: String, CaseIterable, Identifiable {
    case normal
    case upnpError
    case upnpTimeout
    case cgnat
    case offline

    var id: String { rawValue }
}

/// Stub / mock daemon used for SwiftUI previews and automated tests.
/// Never performs network I/O.
final class MockDaemon {
    let scenario: MockScenario
    let fixtureDirectory: URL?

    init(scenario: MockScenario = .normal, fixtureDirectory: URL? = nil) {
        self.scenario = scenario
        self.fixtureDirectory = fixtureDirectory ?? Bundle.main.url(forResource: "Fixtures", withExtension: nil)
    }

    func loadFixture<T: Decodable>(_ filename: String, as type: T.Type = T.self) -> T? {
        let name = (filename as NSString).deletingPathExtension
        let ext = (filename as NSString).pathExtension
        let candidates: [URL?] = [
            fixtureDirectory?.appendingPathComponent(filename),
            Bundle.main.url(forResource: name, withExtension: ext, subdirectory: "Fixtures"),
            Bundle.main.url(forResource: name, withExtension: ext)
        ]
        for case let url? in candidates {
            if let data = try? Data(contentsOf: url),
               let value = try? JSONDecoder().decode(type, from: data) {
                return value
            }
        }
        return nil
    }

    var state: ConsoleState {
        var value = loadFixture("state.json", as: ConsoleState.self)
            ?? (try? JSONDecoder().decode(ConsoleState.self, from: Data(Self.fallbackStateJSON.utf8)))
            ?? Self.builtInState
        value.daemon.transport = scenario == .offline ? "offline" : "mock"
        value.upnp = upnpStatus
        return value
    }

    var library: LibraryResponse {
        loadFixture("library.json", as: LibraryResponse.self) ?? LibraryResponse()
    }

    var trophies: TrophiesResponse {
        loadFixture("trophies.json", as: TrophiesResponse.self) ?? TrophiesResponse()
    }

    var captures: CapturesResponse {
        loadFixture("captures.json", as: CapturesResponse.self) ?? CapturesResponse()
    }

    var saves: SavesResponse {
        loadFixture("saves.json", as: SavesResponse.self) ?? SavesResponse()
    }

    var rawDMs: DMResponse {
        if let loaded = loadFixture("dms.json", as: DMResponse.self) { return loaded }
        // Built-in fallback keeps tests/previews working when bundle resources are unavailable.
        let data = Data(Self.fallbackDMsJSON.utf8)
        return (try? JSONDecoder().decode(DMResponse.self, from: data)) ?? Self.builtInDMs
    }

    var dms: DMResponse {
        DirectMessages.normalize(rawDMs, localUserID: rawDMs.localUserID)
    }

    var upnpStatus: UPnPStatus {
        var status = UPnPStatus()
        status.port = TransportRouter.defaultPort
        switch scenario {
        case .normal:
            status.state = "mapped"
            status.gatewayHint = "gateway.invalid"
            status.externalIP = "198.51.100.42"
            status.internalIP = "console.local"
        case .upnpError:
            status.state = "error"
            status.httpStatus = 500
            status.soapFaultCode = "s:Client"
            status.soapFaultString = "ConflictInMappingEntry"
            status.error = "SOAP AddPortMapping failed: HTTP 500 ConflictInMappingEntry"
            status.gatewayHint = "gateway.invalid"
        case .upnpTimeout:
            status.state = "timeout"
            status.error = "SSDP M-SEARCH timed out: no IGD gateway responded"
        case .cgnat:
            status.state = "error"
            status.cgnatSuspected = true
            status.error = "UPnP reported an address behind CGNAT; local port rules cannot bypass it"
        case .offline:
            status.state = "disabled"
        }
        return status
    }

    var health: HealthResponse {
        HealthResponse(status: "ok", version: "0.1.0", port: TransportRouter.defaultPort,
                       uptimeSeconds: 28440, authenticated: true, upnp: upnpStatus)
    }

    var socialStatus: SocialStatus {
        SocialStatus(enabled: false, bridge: "BotRelayBridge", defaultMode: "OFF",
                     tosRiskNotice: SocialBridgePolicy.tosRiskNotice,
                     health: SocialHealth(bridge: "BotRelayBridge", enabled: false,
                                          endpointConfigured: false))
    }

    private static let fallbackStateJSON = """
    {"schema_version":"1.0","version":"0.1.0","updated_at":"2026-01-01T12:00:00Z","session":{"active":true,"title_id":"JPBN00001","title":"Orbital Kitchen","pid":4210,"started_at":"2026-01-01T11:42:18Z","elapsed_seconds":1062,"telemetry":{"enabled":true,"fps":59.94,"frame_ms":16.68,"flip_count":63642}},"daemon":{"port":49026,"uptime_seconds":28440,"transport":"lan","upnp_enabled":false},"thermals":{"cpu_c":47.2,"gpu_c":51.8},"recent":[{"title_id":"JPBN00002","title":"Pixel Grove","ended_at":"2026-01-01T11:30:00Z","duration_seconds":2715}]}
    """

    private static let builtInState: ConsoleState = {
        var s = ConsoleState()
        s.schemaVersion = "1.0"
        s.version = "0.1.0"
        s.updatedAt = "2026-01-01T12:00:00Z"
        s.session = SessionState(active: true, titleId: "JPBN00001", title: "Orbital Kitchen",
                                 pid: 4210, startedAt: "2026-01-01T11:42:18Z", elapsedSeconds: 1062,
                                 telemetry: Telemetry(enabled: true, fps: 59.94, frameMs: 16.68, flipCount: 63642))
        s.daemon = DaemonInfo(port: 49026, uptimeSeconds: 28440, transport: "lan", upnpEnabled: false, udpEnabled: false)
        s.thermals = Thermals(cpuC: 47.2, gpuC: 51.8)
        s.recent = [RecentActivity(titleId: "JPBN00002", title: "Pixel Grove", endedAt: "2026-01-01T11:30:00Z", durationSeconds: 2715)]
        return s
    }()

    private static let builtInDMs: DMResponse = {
        let local = DMParticipant(id: "local-user", displayName: "You", avatarURL: "https://cdn.invalid/local-user.png", isLocalUser: true)
        func peer(_ id: String, _ name: String) -> DMParticipant {
            DMParticipant(id: id, displayName: name, avatarURL: "https://cdn.invalid/\(id).png", isLocalUser: false)
        }
        func msg(_ id: String, _ sender: String, _ body: String, _ at: String) -> DMMessage {
            DMMessage(id: id, senderId: sender, body: body, sentAt: at, kind: "text")
        }
        return DMResponse(scope: "direct_messages_only", localUserID: "local-user", threads: [
            DMThread(id: "thread-newest", kind: "direct", lastMessageAt: "2026-01-01T12:00:00Z", unread: 1,
                     participants: [local, peer("peer-a", "Ari")], messages: [msg("m-new", "peer-a", "Newest", "2026-01-01T12:00:00Z")]),
            DMThread(id: "thread-a-tie", kind: "direct", lastMessageAt: "2026-01-01T11:00:00Z", unread: 0,
                     participants: [local, peer("peer-b", "Bea")], messages: [msg("m-a", "peer-b", "A tie", "2026-01-01T11:00:00Z")]),
            DMThread(id: "thread-z-tie", kind: "group", lastMessageAt: "2026-01-01T11:00:00Z", unread: 0,
                     participants: [local, peer("peer-c", "Cy"), peer("peer-d", "Dev")], messages: [msg("m-z", "peer-c", "Z tie", "2026-01-01T11:00:00Z")]),
            DMThread(id: "thread-older", kind: "direct", lastMessageAt: "2026-01-01T09:00:00Z", unread: 0,
                     participants: [local, peer("peer-e", "Eve")], messages: [msg("m-old", "peer-e", "Older", "2026-01-01T09:00:00Z")]),
        ])
    }()

    private static let fallbackDMsJSON = """
    {"scope":"direct_messages_only","local_user_id":"local-user","threads":[{"id":"thread-newest","kind":"direct","last_message_at":"2026-01-01T12:00:00Z","unread":1,"participants":[{"id":"local-user","display_name":"You","avatar_url":"https://cdn.invalid/local-user.png","is_local_user":true},{"id":"peer-a","display_name":"Ari","avatar_url":"https://cdn.invalid/peer-a.png","is_local_user":false}],"messages":[{"id":"m-new","sender_id":"peer-a","body":"Newest","sent_at":"2026-01-01T12:00:00Z","kind":"text"}]},{"id":"thread-a-tie","kind":"direct","last_message_at":"2026-01-01T11:00:00Z","unread":0,"participants":[{"id":"local-user","display_name":"You","avatar_url":"https://cdn.invalid/local-user.png","is_local_user":true},{"id":"peer-b","display_name":"Bea","avatar_url":"https://cdn.invalid/peer-b.png","is_local_user":false}],"messages":[{"id":"m-a","sender_id":"peer-b","body":"A tie","sent_at":"2026-01-01T11:00:00Z","kind":"text"}]},{"id":"thread-z-tie","kind":"group","last_message_at":"2026-01-01T11:00:00Z","unread":0,"participants":[{"id":"local-user","display_name":"You","avatar_url":"https://cdn.invalid/local-user.png","is_local_user":true},{"id":"peer-c","display_name":"Cy","avatar_url":"https://cdn.invalid/peer-c.png","is_local_user":false},{"id":"peer-d","display_name":"Dev","avatar_url":"https://cdn.invalid/peer-d.png","is_local_user":false}],"messages":[{"id":"m-z","sender_id":"peer-c","body":"Z tie","sent_at":"2026-01-01T11:00:00Z","kind":"text"}]},{"id":"thread-older","kind":"direct","last_message_at":"2026-01-01T09:00:00Z","unread":0,"participants":[{"id":"local-user","display_name":"You","avatar_url":"https://cdn.invalid/local-user.png","is_local_user":true},{"id":"peer-e","display_name":"Eve","avatar_url":"https://cdn.invalid/peer-e.png","is_local_user":false}],"messages":[{"id":"m-old","sender_id":"peer-e","body":"Older","sent_at":"2026-01-01T09:00:00Z","kind":"text"}]}]}
    """
}
