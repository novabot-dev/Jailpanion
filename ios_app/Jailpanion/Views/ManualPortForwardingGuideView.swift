import SwiftUI
import UIKit

/// Fallback guide for manual router port forwarding when UPnP fails, times out,
/// or is disabled. All values are copyable; no personalization is embedded.
struct ManualPortForwardingGuideView: View {
    @Environment(\.dismiss) private var dismiss
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency

    let details: ManualForwardingDetails
    let upnpStatus: UPnPStatus
    let onRetryUPnP: (() -> Void)?

    @State private var copiedField: String? = nil
    @State private var showAllCopied = false

    private var troubleshooting: [TroubleshootingNote] {
        var notes: [TroubleshootingNote] = [
            TroubleshootingNote(
                title: "Double NAT / AP or bridge mode",
                body: "If two routers perform NAT, forward 49026 on every NAT hop, put the primary router in bridge mode, or connect the console directly to the device handing out WAN addresses."
            ),
            TroubleshootingNote(
                title: "Router UPnP or firewall blocks",
                body: "Some routers block UPnP SSDP/SOAP traffic or deny inbound WAN rules even after a mapping exists. Disable router-level UPnP filtering if needed, allow inbound TCP 49026, and re-check the firewall log."
            ),
            TroubleshootingNote(
                title: "ISP CGNAT",
                body: "If your WAN address is in carrier-grade NAT space, local port forwarding rules alone cannot bypass it. Ask your ISP for a public IP address, use IPv6, or keep the app on LAN / a supported relay."
            )
        ]
        if upnpStatus.cgnatSuspected {
            notes.insert(TroubleshootingNote(
                title: "CGNAT suspected by UPnP",
                body: "The router reported a shared WAN address. Manual forwarding on the local router will not make the console reachable from the public internet until CGNAT is removed.",
                emphasis: true
            ), at: 0)
        }
        return notes
    }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    hero
                    statusCallout
                    connectionCard
                    steps
                    diagnostics
                    troubleshootingSection
                    securityNote
                }
                .padding(.horizontal, 20)
                .padding(.vertical, 16)
                .padding(.bottom, 32)
            }
            .background(JPTheme.canvas)
            .navigationTitle("Manual Port Forwarding")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button("Done") { dismiss() }
                        .foregroundStyle(JPTheme.highlight)
                }
                ToolbarSpacer(.flexible, placement: .topBarTrailing)
                ToolbarItem(placement: .topBarTrailing) {
                    Button {
                        UIPasteboard.general.string = details.copyableText()
                        showAllCopied = true
                        Task {
                            try? await Task.sleep(nanoseconds: 1_600_000_000)
                            showAllCopied = false
                        }
                    } label: {
                        Label(showAllCopied ? "Copied" : "Copy all",
                              systemImage: showAllCopied ? "checkmark" : "doc.on.doc")
                    }
                    .foregroundStyle(JPTheme.highlight)
                    .accessibilityLabel("Copy all port forwarding details")
                }
            }
        }
        .presentationDetents([.large, .medium])
        .presentationDragIndicator(.visible)
        .if(!reduceTransparency && iOS26OrLater) { view in
            view.presentationBackground(.regularMaterial)
        }
    }

    private var iOS26OrLater: Bool {
        if #available(iOS 26.0, *) { return true }
        return false
    }

    private var hero: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 10) {
                Image(systemName: "router")
                    .font(.system(size: 22, weight: .semibold))
                    .foregroundStyle(JPTheme.highlight)
                Text("Manual Setup Guide")
                    .font(.system(size: 24, weight: .bold))
                    .foregroundStyle(JPTheme.textPrimary)
            }
            Text("Use these steps when UPnP is disabled, returns an error, or times out. Forwarding opens a port on your router; Jailpanion still requires the pairing token and HMAC-SHA256 request signing on every call.")
                .font(.system(size: 14))
                .foregroundStyle(JPTheme.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(18)
        .jpCard(elevated: true)
    }

    @ViewBuilder
    private var statusCallout: some View {
        if upnpStatus.isFailure || upnpStatus.cgnatSuspected {
            VStack(alignment: .leading, spacing: 8) {
                Label(upnpStatus.state == "timeout" ? "UPnP timed out" : "UPnP mapping failed",
                      systemImage: "exclamationmark.triangle.fill")
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(JPTheme.highlight)
                Text(upnpStatus.error.isEmpty ? "Automatic port mapping did not complete." : upnpStatus.error)
                    .font(.system(size: 13))
                    .foregroundStyle(JPTheme.textSecondary)
                if upnpStatus.httpStatus != 0 || !upnpStatus.soapFaultCode.isEmpty || !upnpStatus.soapFaultString.isEmpty {
                    Text([
                        upnpStatus.httpStatus != 0 ? "HTTP \(upnpStatus.httpStatus)" : nil,
                        upnpStatus.soapFaultCode.isEmpty ? nil : "Fault: \(upnpStatus.soapFaultCode)",
                        upnpStatus.soapFaultString.isEmpty ? nil : upnpStatus.soapFaultString
                    ].compactMap { $0 }.joined(separator: " · "))
                        .font(.system(size: 12, weight: .medium).monospacedDigit())
                        .foregroundStyle(JPTheme.textMuted)
                }
                if let retry = onRetryUPnP {
                    Button("Retry UPnP", action: retry)
                        .font(.system(size: 13, weight: .semibold))
                        .foregroundStyle(JPTheme.highlight)
                        .padding(.top, 4)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(16)
            .jpCard()
        } else {
            HStack(spacing: 10) {
                Image(systemName: "info.circle")
                    .foregroundStyle(JPTheme.highlight)
                Text("UPnP is OFF (\(upnpStatus.state)). Follow the steps below to forward port \(details.externalPort) manually.")
                    .font(.system(size: 13))
                    .foregroundStyle(JPTheme.textSecondary)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(16)
            .jpCard()
        }
    }

    private var connectionCard: some View {
        VStack(alignment: .leading, spacing: 12) {
            SectionTitle(title: "Copyable connection details", trailing: "TCP / \(details.externalPort)")
            CopyRow(label: "Console LAN IP", value: details.lanDisplay, fieldKey: "lanIP",
                    copiedField: $copiedField)
            CopyRow(label: "Gateway hint", value: details.gatewayDisplay, fieldKey: "gateway",
                    copiedField: $copiedField)
            CopyRow(label: "External port", value: "\(details.externalPort)", fieldKey: "externalPort",
                    copiedField: $copiedField)
            CopyRow(label: "Internal port", value: "\(details.internalPort)", fieldKey: "internalPort",
                    copiedField: $copiedField)
            CopyRow(label: "Protocol", value: details.protocolLabel, fieldKey: "protocol",
                    copiedField: $copiedField)
        }
        .padding(18)
        .jpCard()
    }

    private var steps: some View {
        VStack(alignment: .leading, spacing: 14) {
            SectionTitle(title: "Router setup")
            GuideStep(number: 1, title: "Reserve a static IP / DHCP lease",
                      detail: "In your router's DHCP settings, reserve the console's current LAN IP address (shown above) so it never changes after a reboot.")
            GuideStep(number: 2, title: "Add a port forwarding rule",
                      detail: "Open the router admin page (gateway hint above if available), find Port Forwarding / Virtual Server, and map external \(details.externalPort) to internal \(details.internalPort) → \(details.lanDisplay) using \(details.protocolLabel).")
            GuideStep(number: 3, title: "Enable the WAN endpoint in Jailpanion",
                      detail: "In Settings → Transport / Remote Access, enable the WAN/remote endpoint and enter the console's remote address. Keep the pairing token configured; mandatory HMAC-SHA256 request signing stays active on WAN and LAN alike.")
            GuideStep(number: 4, title: "Test from outside your Wi-Fi",
                      detail: "Disable Wi-Fi and test over cellular or another network. Avoid testing from inside the same LAN, because hairpin / NAT loopback is often unsupported by routers even when the rule is correct.")
        }
        .padding(18)
        .jpCard()
    }

    private var diagnostics: some View {
        VStack(alignment: .leading, spacing: 8) {
            SectionTitle(title: "Reported UPnP state")
            HStack(spacing: 8) {
                GlassPill {
                    Text("State: \(upnpStatus.state)")
                        .font(.system(size: 12, weight: .semibold).monospacedDigit())
                        .foregroundStyle(JPTheme.textPrimary)
                }
                GlassPill {
                    Text("Port: \(upnpStatus.port)")
                        .font(.system(size: 12, weight: .semibold).monospacedDigit())
                        .foregroundStyle(JPTheme.textPrimary)
                }
                if upnpStatus.udpEnabled {
                    GlassPill {
                        Text("UDP: \(upnpStatus.udpMapped ? "mapped" : "enabled")")
                            .font(.system(size: 12, weight: .semibold))
                            .foregroundStyle(JPTheme.textPrimary)
                    }
                }
            }
            if !upnpStatus.externalIP.isEmpty {
                Text("UPnP external address: \(upnpStatus.externalIP)")
                    .font(.system(size: 12).monospacedDigit())
                    .foregroundStyle(JPTheme.textMuted)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    private var troubleshootingSection: some View {
        VStack(alignment: .leading, spacing: 12) {
            SectionTitle(title: "Troubleshooting")
            ForEach(troubleshooting) { note in
                TroubleshootingCard(note: note)
            }
        }
    }

    private var securityNote: some View {
        HStack(alignment: .top, spacing: 10) {
            Image(systemName: "lock.shield")
                .foregroundStyle(JPTheme.highlight)
            Text("Forwarding exposes the daemon port to your WAN interface. Keep the pairing token secret and rotate it if it is ever shared. Disable the WAN endpoint when you no longer need remote access.")
                .font(.system(size: 13))
                .foregroundStyle(JPTheme.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
        }
        .padding(16)
        .jpCard()
    }
}

private struct TroubleshootingNote: Identifiable {
    let title: String
    let body: String
    var emphasis: Bool = false
    var id: String { title }
}

private struct TroubleshootingCard: View {
    let note: TroubleshootingNote

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Label(note.title, systemImage: note.emphasis ? "exclamationmark.octagon.fill" : "questionmark.circle")
                .font(.system(size: 14, weight: .semibold))
                .foregroundStyle(note.emphasis ? JPTheme.highlight : JPTheme.textPrimary)
            Text(note.body)
                .font(.system(size: 13))
                .foregroundStyle(JPTheme.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(14)
        .jpCard(elevated: note.emphasis)
    }
}

private struct GuideStep: View {
    let number: Int
    let title: String
    let detail: String

    var body: some View {
        HStack(alignment: .top, spacing: 12) {
            ZStack {
                Circle()
                    .fill(JPTheme.accent.opacity(0.24))
                    .frame(width: 28, height: 28)
                Text("\(number)")
                    .jpTabular(13, weight: .bold)
                    .foregroundStyle(JPTheme.highlight)
            }
            VStack(alignment: .leading, spacing: 4) {
                Text(title)
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(JPTheme.textPrimary)
                Text(detail)
                    .font(.system(size: 13))
                    .foregroundStyle(JPTheme.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
    }
}

struct CopyRow: View {
    let label: String
    let value: String
    let fieldKey: String
    @Binding var copiedField: String?

    var body: some View {
        HStack(spacing: 10) {
            VStack(alignment: .leading, spacing: 3) {
                Text(label)
                    .font(.system(size: 12))
                    .foregroundStyle(JPTheme.textMuted)
                Text(value)
                    .font(.system(size: 14, weight: .semibold).monospacedDigit())
                    .foregroundStyle(JPTheme.textPrimary)
                    .textSelection(.enabled)
            }
            Spacer()
            Button {
                UIPasteboard.general.string = value
                copiedField = fieldKey
                Task {
                    try? await Task.sleep(nanoseconds: 1_400_000_000)
                    if copiedField == fieldKey { copiedField = nil }
                }
            } label: {
                Image(systemName: copiedField == fieldKey ? "checkmark" : "doc.on.doc")
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(copiedField == fieldKey ? JPTheme.highlight : JPTheme.textSecondary)
                    .frame(width: 34, height: 34)
                    .background(JPTheme.canvas.opacity(0.6))
                    .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
                    .overlay(
                        RoundedRectangle(cornerRadius: 10, style: .continuous)
                            .stroke(JPTheme.hairline, lineWidth: 1)
                    )
            }
            .accessibilityLabel("Copy \(label)")
        }
        .padding(.vertical, 4)
    }
}

private extension View {
    @ViewBuilder
    func `if`<Transform: View>(_ condition: Bool, transform: (Self) -> Transform) -> some View {
        if condition { transform(self) } else { self }
    }
}
