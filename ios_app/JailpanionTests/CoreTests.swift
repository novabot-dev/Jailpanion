import CryptoKit
import Foundation
import XCTest
@testable import JailpanionCore

final class CoreTests: XCTestCase {
    private var fixtureURL: URL {
        let fm = FileManager.default
        if let resourceURL = Bundle.module.resourceURL {
            let bundled = resourceURL.appendingPathComponent("Fixtures")
            if fm.fileExists(atPath: bundled.appendingPathComponent("state.json").path) {
                return bundled
            }
            if fm.fileExists(atPath: resourceURL.appendingPathComponent("state.json").path) {
                return resourceURL
            }
        }
        let source = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent()   // JailpanionTests
            .deletingLastPathComponent()   // ios_app
            .appendingPathComponent("Fixtures")
        if fm.fileExists(atPath: source.appendingPathComponent("state.json").path) {
            return source
        }
        // Fallback: walk up from the test bundle to find Fixtures.
        var cursor = Bundle.module.bundleURL
        for _ in 0..<8 {
            let candidate = cursor.appendingPathComponent("Fixtures")
            if fm.fileExists(atPath: candidate.appendingPathComponent("state.json").path) {
                return candidate
            }
            cursor.deleteLastPathComponent()
        }
        return source
    }

    func testCanonicalHMACSigning() {
        let token = "ephemeral-test-key-material"
        let body = Data("{\"confirm\":true}".utf8)
        let canonical = HMACSigner.canonicalRequest(method: "POST", path: "/v1/power",
                                                     timestamp: "1767200000", body: body)
        let bodyHash = SHA256.hash(data: body).map { String(format: "%02x", $0) }.joined()
        XCTAssertEqual(canonical, "POST\n/v1/power\n1767200000\n\(bodyHash)")
        let sig = HMACSigner.sign(token: token, method: "POST", path: "/v1/power",
                                  timestamp: "1767200000", body: body)
        XCTAssertEqual(sig.count, 64)
        XCTAssertNotEqual(sig, HMACSigner.sign(token: token, method: "GET", path: "/v1/power",
                                               timestamp: "1767200000", body: body))
    }

    func testDMSortingAndAvatarPrivacy() throws {
        let data = try Data(contentsOf: fixtureURL.appendingPathComponent("dms.json"))
        let raw = try JSONDecoder().decode(DMResponse.self, from: data)
        let normalized = DirectMessages.normalize(raw, localUserID: raw.localUserID)
        XCTAssertEqual(normalized.threads.map(\.id),
                       ["thread-newest", "thread-a-tie", "thread-z-tie", "thread-older"])
        for thread in normalized.threads {
            let local = thread.participants.filter { $0.isLocalUser || $0.id == raw.localUserID }
            XCTAssertFalse(local.isEmpty)
            XCTAssertTrue(local.allSatisfy { $0.avatarURL == nil })
            let remote = DirectMessages.remoteAvatarURLs(in: thread, localUserID: raw.localUserID)
            XCTAssertFalse(remote.isEmpty)
            XCTAssertFalse(remote.contains { $0.absoluteString.contains("local-user") })
        }
    }

    func testTransportFailoverAndManualForwardingDetails() {
        XCTAssertEqual(TransportRouter.activeMode(lanReachable: true, wanReachable: true,
                                                 upnpEnabled: true), .lan)
        XCTAssertEqual(TransportRouter.activeMode(lanReachable: false, wanReachable: true,
                                                 upnpEnabled: true), .wan)
        XCTAssertEqual(TransportRouter.activeMode(lanReachable: false, wanReachable: true,
                                                 upnpEnabled: false), .offline)
        XCTAssertEqual(TransportRouter.badgeText(mode: .lan), "LAN :49026")
        XCTAssertEqual(TransportRouter.badgeText(mode: .wan), "WAN UPnP :49026")
        XCTAssertEqual(TransportRouter.badgeText(mode: .offline), "Offline")
        XCTAssertEqual(TransportRouter.targets(lanHost: "console.local", wanHost: "remote.invalid",
                                               upnpEnabled: false).count, 1)
        XCTAssertEqual(TransportRouter.targets(lanHost: "console.local", wanHost: "remote.invalid",
                                               upnpEnabled: true).count, 2)

        var details = ManualForwardingDetails(consoleLANIP: "console.local",
                                              gatewayHint: "gateway.invalid",
                                              udpEnabled: false,
                                              upnpFailureReason: "SSDP M-SEARCH timed out")
        var text = details.copyableText()
        XCTAssertTrue(text.contains("External port: 49026"))
        XCTAssertTrue(text.contains("Internal port: 49026"))
        XCTAssertTrue(text.contains("Protocol: TCP"))
        XCTAssertFalse(text.contains("UDP"))
        details.udpEnabled = true
        text = details.copyableText()
        XCTAssertTrue(text.contains("TCP (and UDP if enabled)"))
        XCTAssertTrue(text.contains("Gateway hint: gateway.invalid"))
    }

    func testSocialBridgeDefaultOffAndToSWarning() async {
        XCTAssertNil(SocialBridgeFactory.make(mode: .botRelay, endpoint: "https://relay.invalid",
                                              token: "unused", enabled: false))
        XCTAssertNil(SocialBridgeFactory.make(mode: .experimentalDaveVoice,
                                              endpoint: "https://relay.invalid",
                                              token: "unused", enabled: false))
        let disabled = BotRelayBridge(endpoint: "https://relay.invalid", token: "unused", enabled: false)
        let result = await disabled.sendPresence([:])
        XCTAssertThrowsError(try result.get())
        XCTAssertFalse(disabled.health().enabled)
        XCTAssertTrue(SocialBridgePolicy.tosRiskNotice.localizedCaseInsensitiveContains("terms of service"))
        XCTAssertTrue(SocialBridgePolicy.tosRiskNotice.localizedCaseInsensitiveContains("account at risk"))
    }

    func testDaveVoiceFrameRoundTrip() {
        let header = ExperimentalDaveVoiceBridge.FrameHeader(version: 1, flags: 0,
                                                              mlsEpoch: 7, frameCounter: 42)
        let frame = ExperimentalDaveVoiceBridge.encodeFrame(header, payload: Data("voice".utf8))
        let decoded = ExperimentalDaveVoiceBridge.decodeFrame(frame)
        XCTAssertNotNil(decoded)
        XCTAssertEqual(decoded?.0.mlsEpoch, 7)
        XCTAssertEqual(decoded?.0.frameCounter, 42)
        XCTAssertEqual(decoded?.1, Data("voice".utf8))
        XCTAssertNil(ExperimentalDaveVoiceBridge.decodeFrame(Data("bad".utf8)))
    }

    func testMockDaemonFixturesAndUPnPFallback() throws {
        let normal = MockDaemon(scenario: .normal, fixtureDirectory: fixtureURL)
        XCTAssertEqual(normal.state.session.titleId, "JPBN00001")
        XCTAssertEqual(normal.dms.threads.first?.id, "thread-newest")
        XCTAssertEqual(normal.upnpStatus.state, "mapped")
        let failure = MockDaemon(scenario: .upnpError, fixtureDirectory: fixtureURL)
        XCTAssertTrue(failure.upnpStatus.isFailure)
        XCTAssertEqual(failure.upnpStatus.httpStatus, 500)
        let timeout = MockDaemon(scenario: .upnpTimeout, fixtureDirectory: fixtureURL)
        XCTAssertEqual(timeout.upnpStatus.state, "timeout")
    }
}
