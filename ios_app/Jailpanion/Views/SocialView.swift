import SwiftUI

/// Social tab: DMs-only inbox plus Settings access (Transport / Remote Access
/// includes the Manual Setup Guide for UPnP fallback).
struct SocialView: View {
    @ObservedObject var client: APIClient
    @Binding var showManualGuide: Bool

    var body: some View {
        VStack(spacing: 0) {
            if !client.settings.socialEnabled {
                HStack(alignment: .top, spacing: 10) {
                    Image(systemName: "lock.shield")
                        .foregroundStyle(JPTheme.highlight)
                    Text("Bridge OFF by default. Zero external traffic until you enable it in Settings and accept the Terms of Service / account-risk notice. DMs shown are 1:1 and group DMs only.")
                        .font(.system(size: 12))
                        .foregroundStyle(JPTheme.textSecondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .padding(14)
                .padding(.horizontal, 20)
                .padding(.top, 8)
            }
            MessagesView(client: client, showManualGuide: $showManualGuide)
        }
        .background(JPTheme.canvas)
    }
}
