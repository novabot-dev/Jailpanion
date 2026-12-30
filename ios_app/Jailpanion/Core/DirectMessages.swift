import Foundation

/// Direct-messages-only policy and deterministic presentation rules.
///
/// Scope: 1:1 DMs and group DMs ONLY. Servers/guilds, channel lists, forums,
/// and announcements are explicitly excluded and never requested or rendered.
/// Ordering: last_message_at descending, deterministic thread ID ascending tie-break.
/// Avatar rule: fetch and render profile pictures for REMOTE DM peers ONLY;
/// never fetch or render the local signed-in user's avatar in thread rows,
/// headers, or bubbles. Participants flagged `is_local_user` (JSON key
/// `is_local_user`) have their `avatar_url` stripped before presentation.
enum DirectMessages {
    static let scope = "direct_messages_only"

    static func sortNewestFirst(_ threads: [DMThread]) -> [DMThread] {
        threads.sorted { lhs, rhs in
            if lhs.lastMessageAt != rhs.lastMessageAt {
                return lhs.lastMessageAt > rhs.lastMessageAt
            }
            return lhs.id < rhs.id
        }
    }

    static func normalize(_ response: DMResponse, localUserID: String) -> DMResponse {
        guard response.scope == scope else {
            return DMResponse(scope: scope, localUserID: localUserID, threads: [])
        }
        let stripped = response.threads.map { thread -> DMThread in
            var copy = thread
            copy.participants = thread.participants.map { participant in
                var p = participant
                if p.isLocalUser || p.id == localUserID {
                    p.avatarURL = nil
                }
                return p
            }
            return copy
        }
        return DMResponse(scope: scope,
                          localUserID: localUserID,
                          threads: sortNewestFirst(stripped))
    }

    static func remoteAvatarURLs(in thread: DMThread, localUserID: String) -> [URL] {
        thread.participants
            .filter { !$0.isLocalUser && $0.id != localUserID }
            .compactMap { $0.avatarURL }
            .compactMap { URL(string: $0) }
    }

    /// Thread row avatar: always a remote peer (or group peer), never the local user.
    static func threadRowAvatarURL(_ thread: DMThread, localUserID: String) -> URL? {
        remoteAvatarURLs(in: thread, localUserID: localUserID).first
    }

    static func displayTitle(_ thread: DMThread, localUserID: String) -> String {
        let peers = thread.participants.filter { !$0.isLocalUser && $0.id != localUserID }
        if thread.isGroup {
            return peers.map(\.displayName).joined(separator: ", ")
        }
        return peers.first?.displayName ?? "Direct Message"
    }
}
