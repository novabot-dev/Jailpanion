import SwiftUI

/// Direct messages only: 1:1 DMs and group DMs, sorted newest-to-oldest by
/// last_message_at descending with a deterministic thread-ID tie-break.
/// Remote peer/participant avatars are fetched for remote users ONLY; the local
/// signed-in user's avatar is never requested or rendered.
struct MessagesView: View {
    @ObservedObject var client: APIClient
    @Binding var showManualGuide: Bool
    @State private var selectedThread: DMThread? = nil

    private var threads: [DMThread] {
        DirectMessages.normalize(client.dms, localUserID: client.settings.localUserID).threads
    }

    var body: some View {
        NavigationStack {
            Group {
                if threads.isEmpty {
                    VStack(spacing: 12) {
                        Image(systemName: "bubble.left.and.bubble.right")
                            .font(.system(size: 36))
                            .foregroundStyle(JPTheme.textMuted)
                        Text("No direct messages")
                            .font(.system(size: 16, weight: .semibold))
                            .foregroundStyle(JPTheme.textPrimary)
                        Text("1:1 and group DMs only. Servers, channel lists, forums, and announcements are not part of Jailpanion.")
                            .font(.system(size: 13))
                            .foregroundStyle(JPTheme.textSecondary)
                            .multilineTextAlignment(.center)
                            .padding(.horizontal, 32)
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                } else {
                    List(threads) { thread in
                        Button {
                            selectedThread = thread
                        } label: {
                            DMThreadRow(
                                thread: thread,
                                localUserID: client.settings.localUserID,
                                remoteAvatarURL: DirectMessages.threadRowAvatarURL(
                                    thread, localUserID: client.settings.localUserID)
                            )
                        }
                        .buttonStyle(.plain)
                        .listRowBackground(Color.clear)
                        .listRowSeparator(.hidden)
                    }
                    .listStyle(.plain)
                    .scrollContentBackground(.hidden)
                }
            }
            .background(JPTheme.canvas)
            .navigationTitle("Direct Messages")
            .navigationBarTitleDisplayMode(.large)
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    NavigationLink {
                        SettingsView(client: client, showManualGuide: $showManualGuide)
                    } label: {
                        Image(systemName: "gearshape")
                            .foregroundStyle(JPTheme.highlight)
                    }
                    .accessibilityLabel("Settings")
                    .navigationTransition(.zoom)
                }
                ToolbarSpacer(.fixed, placement: .topBarTrailing)
                ToolbarItem(placement: .topBarTrailing) {
                    TransportBadge(mode: client.transport, port: client.settings.port)
                }
            }
            .navigationDestination(item: $selectedThread) { thread in
                DMConversationView(thread: thread, localUserID: client.settings.localUserID)
            }
        }
    }
}

private struct DMThreadRow: View {
    let thread: DMThread
    let localUserID: String
    let remoteAvatarURL: URL?

    var body: some View {
        HStack(spacing: 12) {
            RemotePeerAvatar(url: remoteAvatarURL,
                             name: DirectMessages.displayTitle(thread, localUserID: localUserID))
            VStack(alignment: .leading, spacing: 4) {
                HStack {
                    Text(DirectMessages.displayTitle(thread, localUserID: localUserID))
                        .font(.system(size: 14, weight: .semibold))
                        .foregroundStyle(JPTheme.textPrimary)
                        .lineLimit(1)
                    Spacer()
                    Text(thread.lastMessageAt)
                        .font(.system(size: 11).monospacedDigit())
                        .foregroundStyle(JPTheme.textMuted)
                }
                Text(thread.messages.last?.body ?? "Direct message")
                    .font(.system(size: 13))
                    .foregroundStyle(JPTheme.textSecondary)
                    .lineLimit(1)
                if thread.isGroup {
                    Text("Group DM · \(thread.participants.filter { !$0.isLocalUser && $0.id != localUserID }.count) peers")
                        .font(.system(size: 11))
                        .foregroundStyle(JPTheme.highlight)
                }
            }
        }
        .padding(14)
        .jpCard()
        .padding(.vertical, 4)
    }
}

/// Fetches ONLY remote DM peer/participant avatars; never receives the local user's URL.
struct RemotePeerAvatar: View {
    let url: URL?
    let name: String

    private var initials: String {
        name.split(separator: " ").prefix(2).map { String($0.prefix(1)).uppercased() }.joined()
    }

    var body: some View {
        Group {
            if let url {
                AsyncImage(url: url) { phase in
                    switch phase {
                    case .success(let image):
                        image.resizable().scaledToFill()
                    case .failure, .empty:
                        initialsView
                    @unknown default:
                        initialsView
                    }
                }
            } else {
                initialsView
            }
        }
        .frame(width: 44, height: 44)
        .clipShape(Circle())
        .overlay(Circle().stroke(JPTheme.hairline, lineWidth: 1))
        .accessibilityLabel("Remote participant \(name)")
    }

    private var initialsView: some View {
        ZStack {
            Circle().fill(JPTheme.accent.opacity(0.3))
            Text(initials.isEmpty ? "DM" : initials)
                .font(.system(size: 13, weight: .bold))
                .foregroundStyle(JPTheme.highlight)
        }
    }
}

private struct DMConversationView: View {
    let thread: DMThread
    let localUserID: String

    private var remoteAvatars: [URL] {
        DirectMessages.remoteAvatarURLs(in: thread, localUserID: localUserID)
    }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                SectionTitle(title: thread.isGroup ? "Group DM" : "Direct Message",
                             trailing: "\(thread.messages.count) messages")
                ForEach(remoteAvatars, id: \.absoluteString) { url in
                    HStack(spacing: 10) {
                        RemotePeerAvatar(url: url, name: url.lastPathComponent)
                        Text("Remote participant avatar")
                            .font(.system(size: 12))
                            .foregroundStyle(JPTheme.textMuted)
                        Spacer()
                    }
                }
                ForEach(thread.messages) { message in
                    let isLocal = message.authorID == localUserID
                    VStack(alignment: isLocal ? .trailing : .leading, spacing: 4) {
                        Text(message.body)
                            .font(.system(size: 14))
                            .foregroundStyle(JPTheme.textPrimary)
                            .padding(12)
                            .background(isLocal ? JPTheme.accentActive : JPTheme.cardElevated)
                            .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
                        Text(message.createdAt)
                            .font(.system(size: 10).monospacedDigit())
                            .foregroundStyle(JPTheme.textMuted)
                    }
                    .frame(maxWidth: .infinity, alignment: isLocal ? .trailing : .leading)
                }
            }
            .padding(18)
        }
        .background(JPTheme.canvas)
        .navigationTitle(DirectMessages.displayTitle(thread, localUserID: localUserID))
        .navigationBarTitleDisplayMode(.inline)
    }
}
