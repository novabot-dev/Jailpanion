import SwiftUI

struct TrophiesView: View {
    @ObservedObject var client: APIClient

    private var trophies: TrophiesResponse { client.trophies }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    VStack(alignment: .leading, spacing: 6) {
                        Text("Trophies")
                            .font(.system(size: 26, weight: .bold))
                            .foregroundStyle(JPTheme.textPrimary)
                        Text("Local profile \(trophies.localUserId) · read-only console data")
                            .font(.system(size: 12))
                            .foregroundStyle(JPTheme.textMuted)
                    }

                    HStack(spacing: 10) {
                        ForEach(trophies.tiers) { tier in
                            TierTile(tier: tier)
                        }
                    }

                    ForEach(trophies.games) { game in
                        VStack(alignment: .leading, spacing: 12) {
                            HStack {
                                VStack(alignment: .leading, spacing: 3) {
                                    Text(game.title)
                                        .font(.system(size: 15, weight: .semibold))
                                        .foregroundStyle(JPTheme.textPrimary)
                                    Text(game.titleId)
                                        .font(.system(size: 11).monospacedDigit())
                                        .foregroundStyle(JPTheme.textMuted)
                                }
                                Spacer()
                                Text("\(game.unlocked)/\(game.total)")
                                    .jpTabular(14, weight: .semibold)
                                    .foregroundStyle(JPTheme.highlight)
                            }
                            ProgressView(value: game.fraction)
                                .tint(JPTheme.accent)
                            ForEach(game.entries.filter(\.unlocked)) { entry in
                                HStack(spacing: 8) {
                                    Image(systemName: "trophy.fill")
                                        .font(.system(size: 12))
                                        .foregroundStyle(JPTheme.highlight)
                                    Text(entry.name)
                                        .font(.system(size: 13))
                                        .foregroundStyle(JPTheme.textPrimary)
                                    Spacer()
                                    Text(entry.tier)
                                        .font(.system(size: 11))
                                        .foregroundStyle(JPTheme.textSecondary)
                                }
                            }
                        }
                        .padding(18)
                        .jpCard()
                    }
                }
                .padding(.horizontal, 20)
                .padding(.vertical, 16)
                .padding(.bottom, 32)
            }
            .background(JPTheme.canvas)
            .navigationTitle("Trophies")
        }
    }
}

private struct TierTile: View {
    let tier: TierCounter

    private var color: Color {
        switch tier.name.lowercased() {
        case "platinum": return JPTheme.highlight
        case "gold": return Color(hex: 0xE5B84B)
        case "silver": return Color(hex: 0xB8C0CC)
        default: return Color(hex: 0xCD8A5A)
        }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 5) {
                Circle().fill(color).frame(width: 8, height: 8)
                Text(tier.name)
                    .font(.system(size: 11, weight: .semibold))
                    .foregroundStyle(JPTheme.textSecondary)
            }
            Text("\(tier.unlocked)/\(tier.total)")
                .jpTabular(17, weight: .bold)
                .foregroundStyle(JPTheme.textPrimary)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(12)
        .jpCard()
    }
}
