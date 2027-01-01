import SwiftUI

struct PlayView: View {
    @ObservedObject var client: APIClient

    private var session: SessionState { client.state.session }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    hero
                    telemetry
                    thermals
                    recent
                }
                .padding(.horizontal, 20)
                .padding(.vertical, 16)
                .padding(.bottom, 32)
            }
            .background(JPTheme.canvas)
            .navigationTitle("Play")
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    TransportBadge(mode: client.transport, port: client.settings.port)
                }
                ToolbarSpacer(.fixed, placement: .topBarTrailing)
                ToolbarItem(placement: .topBarTrailing) {
                    Button {
                        Task { await client.refreshAll() }
                    } label: {
                        Image(systemName: "arrow.clockwise")
                            .foregroundStyle(JPTheme.highlight)
                    }
                    .accessibilityLabel("Refresh console state")
                }
            }
            .refreshable { await client.refreshAll() }
        }
    }

    private var hero: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                VStack(alignment: .leading, spacing: 6) {
                    Text(session.active ? "Now Playing" : "Console Idle")
                        .font(.system(size: 12, weight: .semibold))
                        .foregroundStyle(JPTheme.textSecondary)
                        .textCase(.uppercase)
                    Text(session.title.isEmpty ? "No active session" : session.title)
                        .font(.system(size: 26, weight: .bold))
                        .foregroundStyle(JPTheme.textPrimary)
                    Text(session.titleId.isEmpty ? "0.1.2" : "Title \(session.titleId) · PID \(session.pid)")
                        .font(.system(size: 13).monospacedDigit())
                        .foregroundStyle(JPTheme.textMuted)
                }
                Spacer()
                Circle()
                    .fill(JPTheme.cobaltGradient)
                    .frame(width: 44, height: 44)
                    .overlay(
                        Image(systemName: session.active ? "play.fill" : "pause.fill")
                            .font(.system(size: 16, weight: .bold))
                            .foregroundStyle(.white)
                    )
            }
            HStack(spacing: 12) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Session time")
                        .font(.system(size: 11))
                        .foregroundStyle(JPTheme.textMuted)
                    Text(formatDuration(session.elapsedSeconds))
                        .jpTabular(20, weight: .semibold)
                        .foregroundStyle(JPTheme.textPrimary)
                }
                Spacer()
                VStack(alignment: .trailing, spacing: 2) {
                    Text("Daemon uptime")
                        .font(.system(size: 11))
                        .foregroundStyle(JPTheme.textMuted)
                    Text(formatDuration(client.state.daemon.uptimeSeconds))
                        .jpTabular(16, weight: .semibold)
                        .foregroundStyle(JPTheme.textSecondary)
                }
            }
            .padding(.top, 8)
        }
        .padding(20)
        .jpCard(elevated: true)
    }

    private var telemetry: some View {
        VStack(alignment: .leading, spacing: 14) {
            SectionTitle(title: "Live Telemetry", trailing: session.telemetry.enabled ? "Active" : "Off")
            HStack(spacing: 12) {
                StatTile(title: "FPS", value: String(format: "%.2f", session.telemetry.fps))
                StatTile(title: "Frame time", value: String(format: "%.2f ms", session.telemetry.frameMs))
                StatTile(title: "Flips", value: "\(session.telemetry.flipCount)")
            }
        }
        .padding(18)
        .jpCard()
    }

    private var thermals: some View {
        VStack(alignment: .leading, spacing: 12) {
            SectionTitle(title: "Thermals", trailing: "°C")
            HStack(spacing: 12) {
                StatTile(title: "CPU", value: String(format: "%.1f°", client.state.thermals.cpuC))
                StatTile(title: "GPU", value: String(format: "%.1f°", client.state.thermals.gpuC))
            }
        }
        .padding(18)
        .jpCard()
    }

    private var recent: some View {
        VStack(alignment: .leading, spacing: 12) {
            SectionTitle(title: "Recent Sessions", trailing: "\(client.state.recent.count)")
            ForEach(client.state.recent) { item in
                HStack {
                    VStack(alignment: .leading, spacing: 4) {
                        Text(item.title)
                            .font(.system(size: 14, weight: .semibold))
                            .foregroundStyle(JPTheme.textPrimary)
                        Text(item.titleId)
                            .font(.system(size: 11).monospacedDigit())
                            .foregroundStyle(JPTheme.textMuted)
                    }
                    Spacer()
                    Text(formatDuration(item.durationSeconds))
                        .jpTabular(14, weight: .semibold)
                        .foregroundStyle(JPTheme.textSecondary)
                }
                .padding(12)
                .jpCard()
            }
        }
    }
}

struct StatTile: View {
    let title: String
    let value: String

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(title)
                .font(.system(size: 11))
                .foregroundStyle(JPTheme.textMuted)
            Text(value)
                .jpTabular(16, weight: .semibold)
                .foregroundStyle(JPTheme.textPrimary)
                .lineLimit(1)
                .minimumScaleFactor(0.7)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(12)
        .jpCard()
    }
}
