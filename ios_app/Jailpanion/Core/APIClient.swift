import Foundation

struct ClientSettings: Codable, Equatable {
    var port: Int = TransportRouter.defaultPort
    var lanHost: String = "console.local"
    var wanHost: String = ""
    var upnpEnabled: Bool = false
    var udpEnabled: Bool = false
    var gatewayHint: String = ""
    var socialEnabled: Bool = false      // DEFAULT OFF: zero external traffic until enabled
    var bridgeMode: BridgeMode = .botRelay
    var socialEndpoint: String = ""
    var localUserID: String = "local-user"
}

enum APIClientError: LocalizedError {
    case missingPairingToken
    case unreachable(String)
    case http(Int, String)
    case mockOffline

    var errorDescription: String? {
        switch self {
        case .missingPairingToken:
            return "Enter the pairing token from the console daemon to sign requests."
        case .unreachable(let detail):
            return "Console unreachable: \(detail)"
        case .http(let code, let detail):
            return "HTTP \(code): \(detail)"
        case .mockOffline:
            return "Mock daemon is in Offline scenario."
        }
    }
}

@MainActor
final class APIClient: ObservableObject {
    @Published var settings: ClientSettings {
        didSet { persistSettings() }
    }
    @Published var state: ConsoleState = ConsoleState()
    @Published var library: LibraryResponse = LibraryResponse()
    @Published var trophies: TrophiesResponse = TrophiesResponse()
    @Published var captures: CapturesResponse = CapturesResponse()
    @Published var saves: SavesResponse = SavesResponse()
    @Published var queue: [QueueItem] = []
    @Published var dms: DMResponse = DMResponse(localUserID: "local-user")
    @Published var socialStatus: SocialStatus = SocialStatus()
    @Published var upnpStatus: UPnPStatus = UPnPStatus()
    @Published var transport: TransportMode = .offline
    @Published var lastError: String? = nil
    @Published var shouldPresentManualGuide: Bool = false
    @Published var manualGuideReason: String? = nil
    @Published var pairingToken: String = ""
    @Published var socialToken: String = ""
    @Published var mockMode: Bool = false
    @Published var mockScenario: MockScenario = .normal
    @Published var daemonEvents: [DaemonEvent] = []

    private let settingsKey = "jailpanion.settings.v1"
    private let pairingAccount = "pairing.token"
    private let socialAccount = "social.bridge.token"
    private let decoder = JSONDecoder()
    private var eventTask: Task<Void, Never>?

    init(mockMode: Bool = false, mockScenario: MockScenario = .normal,
         fixtureDirectory: URL? = nil) {
        if let data = UserDefaults.standard.data(forKey: settingsKey),
           let saved = try? JSONDecoder().decode(ClientSettings.self, from: data) {
            self.settings = saved
        } else {
            self.settings = ClientSettings()
        }
        self.pairingToken = KeychainStore.read(account: pairingAccount) ?? ""
        self.socialToken = KeychainStore.read(account: socialAccount) ?? ""
        self.mockMode = mockMode
        self.mockScenario = mockScenario
        if mockMode {
            applyMock(fixtureDirectory: fixtureDirectory)
        }
    }

    deinit { eventTask?.cancel() }

    var activeBridge: (any SocialBridge)? {
        SocialBridgeFactory.make(mode: settings.bridgeMode,
                                 endpoint: settings.socialEndpoint,
                                 token: socialToken,
                                 enabled: settings.socialEnabled)
    }

    var connectionDetails: ManualForwardingDetails {
        ManualForwardingDetails(
            consoleLANIP: upnpStatus.internalIP.isEmpty ? settings.lanHost : upnpStatus.internalIP,
            gatewayHint: settings.gatewayHint.isEmpty ? upnpStatus.gatewayHint : settings.gatewayHint,
            externalPort: settings.port,
            internalPort: settings.port,
            udpEnabled: settings.udpEnabled,
            upnpFailureReason: upnpStatus.isFailure ? (upnpStatus.error.isEmpty ? upnpStatus.state : upnpStatus.error) : nil
        )
    }

    private func persistSettings() {
        if let data = try? JSONEncoder().encode(settings) {
            UserDefaults.standard.set(data, forKey: settingsKey)
        }
    }

    func updatePairingToken(_ token: String) {
        pairingToken = token.trimmingCharacters(in: .whitespacesAndNewlines)
        if pairingToken.isEmpty {
            _ = KeychainStore.delete(account: pairingAccount)
        } else {
            _ = KeychainStore.write(pairingToken, account: pairingAccount)
        }
    }

    func updateSocialToken(_ token: String) {
        socialToken = token.trimmingCharacters(in: .whitespacesAndNewlines)
        if socialToken.isEmpty {
            _ = KeychainStore.delete(account: socialAccount)
        } else {
            _ = KeychainStore.write(socialToken, account: socialAccount)
        }
    }

    func applyMock(fixtureDirectory: URL? = nil) {
        let mock = MockDaemon(scenario: mockScenario, fixtureDirectory: fixtureDirectory)
        state = mock.state
        library = mock.library
        trophies = mock.trophies
        captures = mock.captures
        saves = mock.saves
        dms = mock.dms
        upnpStatus = mock.upnpStatus
        socialStatus = mock.socialStatus
        queue = mock.library.queue
        transport = mockScenario == .offline ? .offline : .mock
        if upnpStatus.isFailure {
            presentManualGuide(reason: upnpStatus.error)
        }
    }

    func refreshAll() async {
        if mockMode {
            applyMock()
            return
        }
        do {
            state = try await perform(method: "GET", path: "/v1/state", as: ConsoleState.self)
            library = try await perform(method: "GET", path: "/v1/library", as: LibraryResponse.self)
            trophies = try await perform(method: "GET", path: "/v1/trophies", as: TrophiesResponse.self)
            captures = try await perform(method: "GET", path: "/v1/captures", as: CapturesResponse.self)
            saves = try await perform(method: "GET", path: "/v1/saves", as: SavesResponse.self)
            let queueResponse = try await perform(method: "GET", path: "/v1/pkg/queue",
                                                   as: QueueResponse.self)
            queue = queueResponse.items
            upnpStatus = try await perform(method: "GET", path: "/v1/upnp/status", as: UPnPStatus.self)
            socialStatus = try await perform(method: "GET", path: "/v1/social/status", as: SocialStatus.self)
            let dmPayload = try await perform(method: "GET", path: "/v1/social/dms", as: DMResponse.self)
            dms = DirectMessages.normalize(dmPayload, localUserID: settings.localUserID)
            if upnpStatus.isFailure {
                presentManualGuide(reason: upnpStatus.error)
            }
            lastError = nil
        } catch {
            lastError = error.localizedDescription
            if !(error is APIClientError) { transport = .offline }
        }
        startEventStream()
    }

    private func presentManualGuide(reason: String?) {
        manualGuideReason = reason
        shouldPresentManualGuide = true
        NotificationCenter.default.post(name: .jailpanionUPnPMappingFailed, object: reason)
    }

    private func perform<T: Decodable>(method: String, path: String,
                                       body: Data = Data(),
                                       extraHeaders: [String: String] = [:],
                                       as type: T.Type) async throws -> T {
        guard !pairingToken.isEmpty else { throw APIClientError.missingPairingToken }
        let targets = TransportRouter.targets(lanHost: settings.lanHost,
                                              wanHost: settings.wanHost,
                                              upnpEnabled: settings.upnpEnabled,
                                              port: settings.port)
        guard !targets.isEmpty else {
            throw APIClientError.unreachable("configure a console LAN host")
        }
        var lastFailure: Error = APIClientError.unreachable("no transport target")
        for target in targets {
            guard let url = URL(string: "http://\(target.host):\(target.port)\(path)") else { continue }
            var request = URLRequest(url: url)
            request.httpMethod = method
            request.httpBody = body.isEmpty ? nil : body
            request.timeoutInterval = target.mode == .lan ? 2.5 : 6.0
            for (key, value) in HMACSigner.headers(token: pairingToken, method: method,
                                                   path: path, body: body) {
                request.setValue(value, forHTTPHeaderField: key)
            }
            for (key, value) in extraHeaders {
                request.setValue(value, forHTTPHeaderField: key)
            }
            do {
                let (data, response) = try await URLSession.shared.data(for: request)
                guard let http = response as? HTTPURLResponse else {
                    throw APIClientError.unreachable("invalid HTTP response")
                }
                if !(200..<300).contains(http.statusCode) {
                    let detail = String(data: data, encoding: .utf8) ?? ""
                    throw APIClientError.http(http.statusCode, detail)
                }
                transport = target.mode
                return try decoder.decode(type, from: data)
            } catch let error as APIClientError {
                lastFailure = error
                if case .http = error { throw error }
            } catch {
                lastFailure = APIClientError.unreachable(error.localizedDescription)
            }
        }
        transport = .offline
        throw lastFailure
    }

    func toggleUPnP(enabled: Bool, udpEnabled: Bool? = nil, gatewayHint: String? = nil) async {
        settings.upnpEnabled = enabled
        if let udpEnabled { settings.udpEnabled = udpEnabled }
        if let gatewayHint { settings.gatewayHint = gatewayHint }
        if mockMode {
            upnpStatus = MockDaemon(scenario: mockScenario).upnpStatus
            if upnpStatus.isFailure || !enabled {
                presentManualGuide(reason: upnpStatus.isFailure ? upnpStatus.error : "UPnP is disabled")
            }
            return
        }
        let payload: [String: Any] = [
            "enabled": enabled,
            "udp_enabled": settings.udpEnabled,
            "gateway_hint": settings.gatewayHint
        ]
        let body = (try? JSONSerialization.data(withJSONObject: payload)) ?? Data()
        do {
            upnpStatus = try await perform(method: "POST", path: "/v1/upnp/toggle",
                                           body: body, as: UPnPStatus.self)
            if upnpStatus.isFailure {
                presentManualGuide(reason: upnpStatus.error)
            } else {
                shouldPresentManualGuide = false
                manualGuideReason = nil
            }
        } catch {
            lastError = error.localizedDescription
            transport = .offline
            presentManualGuide(reason: error.localizedDescription)
        }
    }

    func launch(titleID: String) async {
        await sendLibraryAction("launch", titleID: titleID)
    }

    func close(titleID: String) async {
        await sendLibraryAction("close", titleID: titleID)
    }

    private func sendLibraryAction(_ action: String, titleID: String) async {
        if mockMode { return }
        let body = (try? JSONSerialization.data(withJSONObject: ["title_id": titleID])) ?? Data()
        _ = try? await perform(method: "POST", path: "/v1/library/\(action)",
                               body: body, as: JPAnyJSON.self)
        await refreshAll()
    }

    func pushPackage(filename: String, data: Data) async throws {
        if mockMode { return }
        _ = try await perform(method: "POST", path: "/v1/pkg/queue", body: data,
                              extraHeaders: ["X-Jailpanion-Filename": filename],
                              as: QueueItem.self)
        await refreshAll()
    }

    func captureData(id: String) async -> Data? {
        if mockMode { return nil }
        guard !pairingToken.isEmpty else { return nil }
        let path = "/v1/captures/\(id)/export"
        guard let url = URL(string: "http://\(settings.lanHost):\(settings.port)\(path)") else {
            return nil
        }
        var request = URLRequest(url: url)
        request.httpMethod = "GET"
        for (key, value) in HMACSigner.headers(token: pairingToken, method: "GET", path: path) {
            request.setValue(value, forHTTPHeaderField: key)
        }
        return try? await URLSession.shared.data(for: request).0
    }

    func guardedPower(_ action: String) async {
        if mockMode { return }
        let body = (try? JSONSerialization.data(withJSONObject: ["action": action, "confirm": true])) ?? Data()
        _ = try? await perform(method: "POST", path: "/v1/power", body: body, as: JPAnyJSON.self)
    }

    func reconnectSocialBridge() async {
        guard let bridge = activeBridge else {
            socialStatus = SocialStatus(enabled: false, bridge: settings.bridgeMode.rawValue,
                                        defaultMode: "OFF",
                                        tosRiskNotice: SocialBridgePolicy.tosRiskNotice)
            return
        }
        socialStatus = SocialStatus(enabled: true, bridge: bridge.mode.rawValue,
                                    defaultMode: "OFF",
                                    tosRiskNotice: SocialBridgePolicy.tosRiskNotice,
                                    health: bridge.health())
        switch await bridge.syncDMs() {
        case .success(let data):
            if let payload = try? decoder.decode(DMResponse.self, from: data) {
                dms = DirectMessages.normalize(payload, localUserID: settings.localUserID)
            }
        case .failure(let error):
            lastError = error.localizedDescription
        }
    }

    func startEventStream() {
        eventTask?.cancel()
        guard !mockMode, !pairingToken.isEmpty, settings.upnpEnabled,
              !settings.wanHost.isEmpty,
              let url = URL(string: "ws://\(settings.wanHost):\(settings.port)/v1/events?\(HMACSigner.signedQuery(token: pairingToken, method: "GET", path: "/v1/events"))") else {
            return
        }
        eventTask = Task { [weak self] in
            guard let self else { return }
            let task = URLSession.shared.webSocketTask(with: url)
            task.resume()
            while !Task.isCancelled {
                do {
                    let message = try await task.receive()
                    guard case .string(let text) = message,
                          let data = text.data(using: .utf8),
                          let event = try? self.decoder.decode(DaemonEvent.self, from: data) else {
                        continue
                    }
                    await MainActor.run {
                        self.daemonEvents.append(event)
                        if self.daemonEvents.count > 100 { self.daemonEvents.removeFirst() }
                        if event.type == "upnp.status",
                           let payload = event.payload,
                           case .object(let map) = payload,
                           let stateValue = map["state"],
                           case .string(let stateString) = stateValue,
                           stateString == "error" || stateString == "timeout" {
                            let reason: String?
                            if let err = map["error"], case .string(let s) = err { reason = s }
                            else { reason = stateString }
                            self.presentManualGuide(reason: reason)
                        }
                    }
                } catch {
                    break
                }
            }
            task.cancel(with: .normalClosure, reason: nil)
        }
    }
}

private struct QueueResponse: Decodable {
    let items: [QueueItem]
}
