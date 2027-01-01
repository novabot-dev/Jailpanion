import Foundation

// MARK: - Live presence & daemon state

struct Telemetry: Codable, Equatable {
    var enabled: Bool = false
    var fps: Double = 0
    var frameMs: Double = 0
    var flipCount: Int = 0

    enum CodingKeys: String, CodingKey {
        case enabled, fps
        case frameMs = "frame_ms"
        case flipCount = "flip_count"
    }
}

struct SessionState: Codable, Equatable, Identifiable {
    var active: Bool = false
    var titleId: String = ""
    var title: String = ""
    var pid: Int = 0
    var startedAt: String = ""
    var elapsedSeconds: Double = 0
    var telemetry: Telemetry = Telemetry()

    enum CodingKeys: String, CodingKey {
        case active
        case titleId = "title_id"
        case title, pid
        case startedAt = "started_at"
        case elapsedSeconds = "elapsed_seconds"
        case telemetry
    }

    var id: String { titleId.isEmpty ? "idle" : titleId }
}

struct DaemonInfo: Codable, Equatable {
    var port: Int = 49026
    var uptimeSeconds: Double = 0
    var transport: String = "lan"
    var upnpEnabled: Bool = false
    var udpEnabled: Bool = false

    enum CodingKeys: String, CodingKey {
        case port
        case uptimeSeconds = "uptime_seconds"
        case transport
        case upnpEnabled = "upnp_enabled"
        case udpEnabled = "udp_enabled"
    }
}

struct Thermals: Codable, Equatable {
    var cpuC: Double = 0
    var gpuC: Double = 0

    enum CodingKeys: String, CodingKey {
        case cpuC = "cpu_c"
        case gpuC = "gpu_c"
    }
}

struct RecentActivity: Codable, Equatable, Identifiable {
    var titleId: String
    var title: String
    var endedAt: String
    var durationSeconds: Double

    enum CodingKeys: String, CodingKey {
        case titleId = "title_id"
        case title
        case endedAt = "ended_at"
        case durationSeconds = "duration_seconds"
    }

    var id: String { "\(titleId)-\(endedAt)" }
}

struct UPnPStatus: Codable, Equatable {
    var state: String = "disabled"
    var error: String = ""
    var httpStatus: Int = 0
    var soapFaultCode: String = ""
    var soapFaultString: String = ""
    var gatewayHint: String = ""
    var externalIP: String = ""
    var internalIP: String = ""
    var port: Int = 49026
    var udpEnabled: Bool = false
    var udpMapped: Bool = false
    var leaseSeconds: Int = 3600
    var cgnatSuspected: Bool = false
    var mappedAtEpoch: Int64 = 0

    enum CodingKeys: String, CodingKey {
        case state, error
        case httpStatus = "http_status"
        case soapFaultCode = "soap_fault_code"
        case soapFaultString = "soap_fault_string"
        case gatewayHint = "gateway_hint"
        case externalIP = "external_ip"
        case internalIP = "internal_ip"
        case port
        case udpEnabled = "udp_enabled"
        case udpMapped = "udp_mapped"
        case leaseSeconds = "lease_seconds"
        case cgnatSuspected = "cgnat_suspected"
        case mappedAtEpoch = "mapped_at_epoch"
    }

    var isFailure: Bool { state == "error" || state == "timeout" }
}

struct ConsoleState: Codable, Equatable {
    var schemaVersion: String = "1.0"
    var version: String = "0.1.2"
    var updatedAt: String = ""
    var session: SessionState = SessionState()
    var daemon: DaemonInfo = DaemonInfo()
    var thermals: Thermals = Thermals()
    var recent: [RecentActivity] = []
    var upnp: UPnPStatus? = nil

    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version"
        case version
        case updatedAt = "updated_at"
        case session, daemon, thermals, recent, upnp
    }
}

struct HealthResponse: Codable, Equatable {
    var status: String
    var version: String
    var port: Int
    var uptimeSeconds: Double
    var authenticated: Bool
    var upnp: UPnPStatus? = nil

    enum CodingKeys: String, CodingKey {
        case status, version, port
        case uptimeSeconds = "uptime_seconds"
        case authenticated, upnp
    }
}

// MARK: - Library, captures, saves, trophies

struct StorageUsage: Codable, Equatable {
    var totalBytes: Int64 = 0
    var usedBytes: Int64 = 0
    var freeBytes: Int64 = 0

    enum CodingKeys: String, CodingKey {
        case totalBytes = "total_bytes"
        case usedBytes = "used_bytes"
        case freeBytes = "free_bytes"
    }

    var usedFraction: Double {
        guard totalBytes > 0 else { return usedBytes > 0 ? 0.5 : 0 }
        return min(1, max(0, Double(usedBytes) / Double(totalBytes)))
    }
}

struct LibraryItem: Codable, Equatable, Identifiable {
    var titleId: String
    var name: String
    var version: String
    var sizeBytes: Int64
    var category: String
    var icon: String? = nil
    var installedAt: String? = nil
    var launchable: Bool = true

    enum CodingKeys: String, CodingKey {
        case titleId = "title_id"
        case name, version
        case sizeBytes = "size_bytes"
        case category, icon
        case installedAt = "installed_at"
        case launchable
    }

    var id: String { titleId }
}

struct QueueItem: Codable, Equatable, Identifiable {
    var id: String
    var filename: String
    var sizeBytes: Int64
    var receivedBytes: Int64
    var progressPercent: Int = 100
    var status: String
    var createdAt: String

    enum CodingKeys: String, CodingKey {
        case id, filename
        case sizeBytes = "size_bytes"
        case receivedBytes = "received_bytes"
        case progressPercent = "progress_percent"
        case status
        case createdAt = "created_at"
    }
}

struct LibraryResponse: Codable, Equatable {
    var schemaVersion: String = "1.0"
    var storage: StorageUsage = StorageUsage()
    var items: [LibraryItem] = []
    var queue: [QueueItem] = []
    var readOnlyWarnings: [String] = []

    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version"
        case storage, items, queue
        case readOnlyWarnings = "read_only_warnings"
    }
}

struct CaptureItem: Codable, Equatable, Identifiable {
    var id: String
    var kind: String
    var titleId: String? = nil
    var filename: String
    var createdAt: String
    var sizeBytes: Int64
    var mediaURL: String

    enum CodingKeys: String, CodingKey {
        case id, kind
        case titleId = "title_id"
        case filename
        case createdAt = "created_at"
        case sizeBytes = "size_bytes"
        case mediaURL = "media_url"
    }
}

struct CapturesResponse: Codable, Equatable {
    var schemaVersion: String = "1.0"
    var items: [CaptureItem] = []

    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version"
        case items
    }
}

struct SaveItem: Codable, Equatable, Identifiable {
    var id: String
    var titleId: String
    var sizeBytes: Int64
    var fileCount: Int
    var modifiedAt: String

    enum CodingKeys: String, CodingKey {
        case id
        case titleId = "title_id"
        case sizeBytes = "size_bytes"
        case fileCount = "file_count"
        case modifiedAt = "modified_at"
    }
}

struct SavesResponse: Codable, Equatable {
    var schemaVersion: String = "1.0"
    var items: [SaveItem] = []

    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version"
        case items
    }
}

struct TierCounter: Codable, Equatable, Identifiable {
    var name: String
    var unlocked: Int
    var total: Int
    var id: String { name }
}

struct TrophyEntry: Codable, Equatable, Identifiable {
    var id: String
    var name: String
    var tier: String
    var unlocked: Bool
    var unlockedAt: String? = nil
    var description: String? = nil

    enum CodingKeys: String, CodingKey {
        case id, name, tier, unlocked
        case unlockedAt = "unlocked_at"
        case description
    }
}

struct TrophyGame: Codable, Equatable, Identifiable {
    var titleId: String
    var title: String
    var unlocked: Int
    var total: Int
    var entries: [TrophyEntry]

    enum CodingKeys: String, CodingKey {
        case titleId = "title_id"
        case title, unlocked, total, entries
    }

    var id: String { titleId }
    var fraction: Double {
        total > 0 ? Double(unlocked) / Double(total) : 0
    }
}

struct TrophiesResponse: Codable, Equatable {
    var schemaVersion: String = "1.0"
    var localUserId: String = "local-user"
    var tiers: [TierCounter] = []
    var games: [TrophyGame] = []

    enum CodingKeys: String, CodingKey {
        case schemaVersion = "schema_version"
        case localUserId = "local_user_id"
        case tiers, games
    }
}

// MARK: - DMs only (no servers, guilds, channels, forums, announcements)

struct DMParticipant: Codable, Equatable, Identifiable, Hashable {
    var id: String
    var displayName: String
    var avatarURL: String? = nil
    var isLocalUser: Bool = false

    enum CodingKeys: String, CodingKey {
        case id
        case displayName = "display_name"
        case avatarURL = "avatar_url"
        case isLocalUser = "is_local_user"
    }
}

struct DMMessage: Codable, Equatable, Identifiable, Hashable {
    var id: String
    var authorID: String
    var createdAt: String
    var body: String

    enum CodingKeys: String, CodingKey {
        case id
        case authorID = "author_id"
        case createdAt = "created_at"
        case body
    }
}

struct DMThread: Codable, Equatable, Identifiable, Hashable {
    var id: String
    var lastMessageAt: String
    var isGroup: Bool
    var participants: [DMParticipant]
    var messages: [DMMessage]

    enum CodingKeys: String, CodingKey {
        case id
        case lastMessageAt = "last_message_at"
        case isGroup = "is_group"
        case participants, messages
    }
}

struct DMResponse: Codable, Equatable {
    var scope: String = "direct_messages_only"
    var localUserID: String
    var threads: [DMThread] = []

    enum CodingKeys: String, CodingKey {
        case scope
        case localUserID = "local_user_id"
        case threads
    }
}

// MARK: - Diagnostics & events

struct SocialHealth: Codable, Equatable {
    var bridge: String = "BotRelayBridge"
    var enabled: Bool = false
    var endpointConfigured: Bool = false
    var transport: String? = nil
    var voiceFrame: String? = nil
    var transformHookInstalled: Bool? = nil

    enum CodingKeys: String, CodingKey {
        case bridge, enabled
        case endpointConfigured = "endpoint_configured"
        case transport
        case voiceFrame = "voice_frame"
        case transformHookInstalled = "transform_hook_installed"
    }
}

struct SocialStatus: Codable, Equatable {
    var enabled: Bool = false
    var bridge: String = "BotRelayBridge"
    var defaultMode: String = "OFF"
    var tosRiskNotice: String = ""
    var health: SocialHealth? = nil

    enum CodingKeys: String, CodingKey {
        case enabled, bridge
        case defaultMode = "default"
        case tosRiskNotice = "tos_risk_notice"
        case health
    }
}

struct DaemonEvent: Codable, Equatable {
    var type: String
    var at: String? = nil
    var seq: Int? = nil
    var payload: JPAnyJSON? = nil
}

/// Lightweight JSON value wrapper for flexible WebSocket event payloads.
enum JPAnyJSON: Codable, Equatable {
    case string(String)
    case number(Double)
    case bool(Bool)
    case null
    case array([JPAnyJSON])
    case object([String: JPAnyJSON])

    init(from decoder: Decoder) throws {
        let c = try decoder.singleValueContainer()
        if c.decodeNil() { self = .null }
        else if let b = try? c.decode(Bool.self) { self = .bool(b) }
        else if let n = try? c.decode(Double.self) { self = .number(n) }
        else if let s = try? c.decode(String.self) { self = .string(s) }
        else if let a = try? c.decode([JPAnyJSON].self) { self = .array(a) }
        else if let o = try? c.decode([String: JPAnyJSON].self) { self = .object(o) }
        else { self = .null }
    }

    func encode(to encoder: Encoder) throws {
        var c = encoder.singleValueContainer()
        switch self {
        case .string(let s): try c.encode(s)
        case .number(let n): try c.encode(n)
        case .bool(let b): try c.encode(b)
        case .null: try c.encodeNil()
        case .array(let a): try c.encode(a)
        case .object(let o): try c.encode(o)
        }
    }
}
