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
        let url: URL?
        if let dir = fixtureDirectory {
            url = dir.appendingPathComponent(filename)
        } else {
            url = Bundle.main.url(forResource: "state", withExtension: "json")
        }
        guard let resolved = url,
              let data = try? Data(contentsOf: resolved),
              let value = try? JSONDecoder().decode(type, from: data) else { return nil }
        return value
    }

    var state: ConsoleState {
        var value = loadFixture("state.json", as: ConsoleState.self) ?? ConsoleState()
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
        loadFixture("dms.json", as: DMResponse.self) ?? DMResponse(localUserID: "local-user")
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
}
