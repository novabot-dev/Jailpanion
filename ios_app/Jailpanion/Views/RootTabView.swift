import SwiftUI

enum JPTab: String, CaseIterable, Identifiable {
    case play, explore, library, trophies, social
    var id: String { rawValue }

    var title: String {
        switch self {
        case .play: return "Play"
        case .explore: return "Explore"
        case .library: return "Library"
        case .trophies: return "Trophies"
        case .social: return "Social"
        }
    }

    var symbol: String {
        switch self {
        case .play: return "gamecontroller.fill"
        case .explore: return "compass"
        case .library: return "square.stack.3d.up.fill"
        case .trophies: return "trophy.fill"
        case .social: return "bubble.left.and.bubble.right.fill"
        }
    }
}

struct RootTabView: View {
    @ObservedObject var client: APIClient
    @State private var selection: JPTab = .play
    @State private var showManualGuide = false
    @State private var showSettings = false

    private var upnpFallbackNeeded: Bool {
        client.upnpStatus.isFailure || client.upnpStatus.cgnatSuspected
    }

    var body: some View {
        TabView(selection: $selection) {
            PlayView(client: client).tabItem { Label(JPTab.play.title, systemImage: JPTab.play.symbol) }.tag(JPTab.play)
            ExploreView(client: client).tabItem { Label(JPTab.explore.title, systemImage: JPTab.explore.symbol) }.tag(JPTab.explore)
            LibraryView(client: client).tabItem { Label(JPTab.library.title, systemImage: JPTab.library.symbol) }.tag(JPTab.library)
            TrophiesView(client: client).tabItem { Label(JPTab.trophies.title, systemImage: JPTab.trophies.symbol) }.tag(JPTab.trophies)
            SocialView(client: client, showManualGuide: $showManualGuide)
                .tabItem { Label(JPTab.social.title, systemImage: JPTab.social.symbol) }.tag(JPTab.social)
        }
        .tint(JPTheme.highlight)
        .overlay(alignment: .bottomTrailing) {
            // Liquid Glass is restricted to floating chrome, never content grids.
            GlassFloatingBar {
                HStack(spacing: 8) {
                    if upnpFallbackNeeded {
                        Button {
                            showManualGuide = true
                        } label: {
                            Label("Port Guide", systemImage: "router")
                                .font(.system(size: 12, weight: .semibold))
                                .foregroundStyle(JPTheme.textPrimary)
                        }
                        .accessibilityLabel("Open Manual Port Forwarding Guide")
                        .glassPillStyle()
                    }
                    Button {
                        showSettings = true
                    } label: {
                        Image(systemName: "gearshape.fill")
                            .font(.system(size: 14, weight: .semibold))
                            .foregroundStyle(JPTheme.textPrimary)
                            .frame(width: 26, height: 26)
                    }
                    .accessibilityLabel("Open Settings")
                    .glassPillStyle()
                }
                .padding(.trailing, 16)
                .padding(.bottom, 78)
            }
        }
        .sheet(isPresented: $showSettings) {
            NavigationStack {
                SettingsView(client: client, showManualGuide: $showManualGuide)
            }
            .background(JPTheme.canvas)
        }
        // Automatic fallback sheet whenever UPnP mapping errors or times out.
        .sheet(isPresented: $showManualGuide) {
            ManualPortForwardingGuideView(
                details: client.connectionDetails,
                upnpStatus: client.upnpStatus,
                onRetryUPnP: {
                    showManualGuide = false
                    Task { await client.toggleUPnP(enabled: true) }
                }
            )
        }
        .onChange(of: client.shouldPresentManualGuide) { _, present in
            if present {
                showManualGuide = true
                client.shouldPresentManualGuide = false
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: .jailpanionUPnPMappingFailed)) { _ in
            showManualGuide = true
        }
        .task {
            await client.refreshAll()
            if client.upnpStatus.isFailure {
                showManualGuide = true
            }
        }
    }
}
