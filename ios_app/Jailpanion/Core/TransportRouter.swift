import Foundation

enum TransportMode: String, Equatable {
    case lan
    case wan
    case offline
    case mock
}

struct ConnectionTarget: Equatable {
    let host: String
    let port: Int
    let mode: TransportMode
}

/// LAN-first failover with optional UPnP WAN fallback.
enum TransportRouter {
    static let defaultPort = 49026

    static func targets(lanHost: String, wanHost: String,
                        upnpEnabled: Bool, port: Int = defaultPort) -> [ConnectionTarget] {
        var result: [ConnectionTarget] = []
        if !lanHost.isEmpty {
            result.append(ConnectionTarget(host: lanHost, port: port, mode: .lan))
        }
        if upnpEnabled && !wanHost.isEmpty && wanHost != lanHost {
            result.append(ConnectionTarget(host: wanHost, port: port, mode: .wan))
        }
        return result
    }

    static func activeMode(lanReachable: Bool, wanReachable: Bool,
                           upnpEnabled: Bool, mock: Bool = false) -> TransportMode {
        if mock { return .mock }
        if lanReachable { return .lan }
        if upnpEnabled && wanReachable { return .wan }
        return .offline
    }

    static func badgeText(mode: TransportMode, port: Int = defaultPort) -> String {
        switch mode {
        case .lan: return "LAN :\(port)"
        case .wan: return "WAN UPnP :\(port)"
        case .offline: return "Offline"
        case .mock: return "Mock :\(port)"
        }
    }
}

/// Copyable values shown in the Manual Port Forwarding Guide when UPnP fails,
/// times out, or is disabled.
struct ManualForwardingDetails: Equatable {
    var consoleLANIP: String
    var gatewayHint: String?
    var externalPort: Int = TransportRouter.defaultPort
    var internalPort: Int = TransportRouter.defaultPort
    var udpEnabled: Bool = false
    var upnpFailureReason: String? = nil

    var protocolLabel: String {
        udpEnabled ? "TCP (and UDP if enabled)" : "TCP"
    }

    var gatewayDisplay: String {
        guard let hint = gatewayHint, !hint.isEmpty else { return "Not reported" }
        return hint
    }

    var lanDisplay: String {
        consoleLANIP.isEmpty ? "Not reported by daemon" : consoleLANIP
    }

    func copyableText() -> String {
        var lines = [
            "Jailpanion Manual Port Forwarding",
            "Console LAN IP: \(lanDisplay)",
            "Gateway hint: \(gatewayDisplay)",
            "External port: \(externalPort)",
            "Internal port: \(internalPort)",
            "Protocol: \(protocolLabel)"
        ]
        if let reason = upnpFailureReason, !reason.isEmpty {
            lines.append("UPnP status: \(reason)")
        }
        return lines.joined(separator: "\n")
    }
}
