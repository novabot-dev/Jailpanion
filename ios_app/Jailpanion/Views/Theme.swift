import SwiftUI

enum JPTheme {
    static let canvas = Color(red: 0, green: 0, blue: 0)
    static let card = Color(hex: 0x121314)
    static let cardElevated = Color(hex: 0x181818)
    static let hairline = Color(red: 229 / 255, green: 229 / 255, blue: 229 / 255).opacity(0.18)
    static let accent = Color(hex: 0x0070D1)
    static let accentPressed = Color(hex: 0x0064B7)
    static let accentActive = Color(hex: 0x004D8D)
    static let highlight = Color(hex: 0x53B1FF)
    static let textPrimary = Color.white
    static let textSecondary = Color(red: 229 / 255, green: 229 / 255, blue: 229 / 255).opacity(0.72)
    static let textMuted = Color(red: 229 / 255, green: 229 / 255, blue: 229 / 255).opacity(0.48)

    static let cobaltGradient = LinearGradient(
        colors: [accent, highlight],
        startPoint: .topLeading,
        endPoint: .bottomTrailing
    )
}

extension Color {
    init(hex: UInt32) {
        self.init(red: Double((hex >> 16) & 0xFF) / 255,
                  green: Double((hex >> 8) & 0xFF) / 255,
                  blue: Double(hex & 0xFF) / 255)
    }
}

extension View {
    func jpCard(elevated: Bool = false) -> some View {
        background(elevated ? JPTheme.cardElevated : JPTheme.card)
            .clipShape(RoundedRectangle(cornerRadius: 18, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 18, style: .continuous)
                    .stroke(JPTheme.hairline, lineWidth: 1)
            )
    }

    func jpTabular(_ size: CGFloat = 15, weight: Font.Weight = .semibold) -> some View {
        font(.system(size: size, weight: weight).monospacedDigit())
    }

    func jpPressable(_ pressed: Binding<Bool>) -> some View {
        scaleEffect(pressed.wrappedValue ? 0.98 : 1)
            .animation(.easeOut(duration: 0.12), value: pressed.wrappedValue)
    }
}

/// Liquid Glass is applied strictly to floating chrome, pills, and sheets —
/// never to dense lists or cover grids. Honors Reduce Transparency.
struct GlassPill<Content: View>: View {
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency
    let content: Content

    init(@ViewBuilder content: () -> Content) {
        self.content = content()
    }

    var body: some View {
        content
            .padding(.horizontal, 14)
            .padding(.vertical, 8)
            .modifier(GlassPillSurface(reduceTransparency: reduceTransparency))
    }
}

struct GlassPillStyle: ViewModifier {
    @Environment(\.accessibilityReduceTransparency) private var systemReduceTransparency
    var reduced: Bool? = nil

    func body(content: Content) -> some View {
        let isReduced = reduced ?? systemReduceTransparency
        if isReduced {
            content
                .padding(.horizontal, 14)
                .padding(.vertical, 8)
                .background(JPTheme.cardElevated)
                .clipShape(Capsule())
                .overlay(Capsule().stroke(JPTheme.hairline, lineWidth: 1))
        } else if #available(iOS 26.0, *) {
            content
                .padding(.horizontal, 14)
                .padding(.vertical, 8)
                .glassEffect(.regular, in: .capsule)
        } else {
            content
                .padding(.horizontal, 14)
                .padding(.vertical, 8)
                .background(JPTheme.cardElevated.opacity(0.9))
                .clipShape(Capsule())
                .overlay(Capsule().stroke(JPTheme.hairline, lineWidth: 1))
        }
    }
}

extension View {
    func glassPillStyle() -> some View {
        modifier(GlassPillStyle())
    }
}

private struct GlassPillSurface: ViewModifier {
    let reduceTransparency: Bool

    func body(content: Content) -> some View {
        if reduceTransparency {
            content
                .background(JPTheme.cardElevated)
                .clipShape(Capsule())
                .overlay(Capsule().stroke(JPTheme.hairline, lineWidth: 1))
        } else if #available(iOS 26.0, *) {
            content.glassEffect(.regular, in: .capsule)
        } else {
            content
                .background(JPTheme.cardElevated.opacity(0.9))
                .clipShape(Capsule())
                .overlay(Capsule().stroke(JPTheme.hairline, lineWidth: 1))
        }
    }
}

struct GlassFloatingBar<Content: View>: View {
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency
    let content: Content

    init(@ViewBuilder content: () -> Content) {
        self.content = content()
    }

    var body: some View {
        if #available(iOS 26.0, *), !reduceTransparency {
            GlassEffectContainer(spacing: 8) { content }
        } else {
            content
        }
    }
}

struct TransportBadge: View {
    let mode: TransportMode
    let port: Int

    var body: some View {
        GlassPill {
            HStack(spacing: 7) {
                Circle()
                    .fill(mode == .offline ? JPTheme.textMuted : JPTheme.highlight)
                    .frame(width: 7, height: 7)
                Text(TransportRouter.badgeText(mode: mode, port: port))
                    .font(.system(size: 12, weight: .semibold).monospacedDigit())
                    .foregroundStyle(JPTheme.textPrimary)
            }
        }
        .accessibilityLabel("Transport \(TransportRouter.badgeText(mode: mode, port: port))")
    }
}

struct SectionTitle: View {
    let title: String
    var trailing: String? = nil

    var body: some View {
        HStack {
            Text(title)
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(JPTheme.textSecondary)
                .textCase(.uppercase)
            Spacer()
            if let trailing {
                Text(trailing)
                    .font(.system(size: 12, weight: .medium).monospacedDigit())
                    .foregroundStyle(JPTheme.textMuted)
            }
        }
    }
}

func formatBytes(_ bytes: Int64) -> String {
    guard bytes > 0 else { return "0 B" }
    let units = ["B", "KB", "MB", "GB", "TB"]
    var value = Double(bytes)
    var idx = 0
    while value >= 1024 && idx < units.count - 1 {
        value /= 1024
        idx += 1
    }
    return String(format: "%.1f %@", value, units[idx])
}

func formatDuration(_ seconds: Double) -> String {
    let total = max(0, Int(seconds))
    let h = total / 3600
    let m = (total % 3600) / 60
    let s = total % 60
    return String(format: "%02d:%02d:%02d", h, m, s)
}
