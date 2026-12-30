import SwiftUI

struct SettingsView: View {
    @ObservedObject var client: APIClient
    @Binding var showManualGuide: Bool
    @State private var pairingDraft: String = ""
    @State private var socialTokenDraft: String = ""
    @State private var portDraft: String = "49026"
    @State private var lanHostDraft: String = "console.local"
    @State private var wanHostDraft: String = ""
    @State private var gatewayDraft: String = ""
    @State private var socialEndpointDraft: String = ""
    @State private var showToSAcceptance = false
    @State private var showEraseConfirmation = false
    @State private var savedNotice: String? = nil

    private var upnpFailureActive: Bool {
        client.upnpStatus.isFailure || client.upnpStatus.cgnatSuspected
    }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                header
                transportSection
                remoteAccessSection
                pairingSection
                socialSection
                diagnosticsSection
                mockSection
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 16)
            .padding(.bottom, 40)
        }
        .background(JPTheme.canvas)
        .navigationTitle("Settings")
        .navigationBarTitleDisplayMode(.large)
        .onAppear {
            pairingDraft = client.pairingToken
            socialTokenDraft = client.socialToken
            portDraft = String(client.settings.port)
            lanHostDraft = client.settings.lanHost
            wanHostDraft = client.settings.wanHost
            gatewayDraft = client.settings.gatewayHint
            socialEndpointDraft = client.settings.socialEndpoint
        }
        .alert("Enable external messaging bridge?", isPresented: $showToSAcceptance) {
            Button("Cancel", role: .cancel) {}
            Button("I understand the risk", role: .destructive) {
                client.settings.socialEnabled = true
                Task { await client.reconnectSocialBridge() }
            }
        } message: {
            Text(SocialBridgePolicy.tosRiskNotice)
        }
        .alert("Clear pairing token?", isPresented: $showEraseConfirmation) {
            Button("Cancel", role: .cancel) {}
            Button("Clear", role: .destructive) {
                client.updatePairingToken("")
                pairingDraft = ""
            }
        } message: {
            Text("The Keychain token will be removed. Requests will fail until a new console pairing token is entered.")
        }
    }

    private var header: some View {
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 4) {
                Text("Jailpanion Settings")
                    .font(.system(size: 22, weight: .bold))
                    .foregroundStyle(JPTheme.textPrimary)
                Text("Version 0.1.0 · LAN-first companion for a jailbroken 9.00 GoldHEN console")
                    .font(.system(size: 13))
                    .foregroundStyle(JPTheme.textSecondary)
            }
            Spacer()
            TransportBadge(mode: client.transport, port: client.settings.port)
        }
    }

    private var transportSection: some View {
        VStack(alignment: .leading, spacing: 14) {
            SectionTitle(title: "Transport / Remote Access", trailing: "Port \(client.settings.port)")
            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text("LAN host")
                        .font(.system(size: 12))
                        .foregroundStyle(JPTheme.textMuted)
                    TextField("console.local", text: $lanHostDraft)
                        .textFieldStyle(.plain)
                        .foregroundStyle(JPTheme.textPrimary)
                        .autocorrectionDisabled()
                        .textInputAutocapitalization(.never)
                        .jpTabular(14, weight: .medium)
                }
                Spacer()
                Button("Apply") {
                    client.settings.lanHost = lanHostDraft.trimmingCharacters(in: .whitespacesAndNewlines)
                    persist()
                }
                .foregroundStyle(JPTheme.highlight)
            }

            Toggle(isOn: Binding(
                get: { client.settings.upnpEnabled },
                set: { value in
                    _ = Task { await client.toggleUPnP(enabled: value) }
                }
            )) {
                VStack(alignment: .leading, spacing: 3) {
                    Text("UPnP IGD port mapping")
                        .font(.system(size: 14, weight: .semibold))
                    Text("OFF by default. Requests SSDP → SOAP AddPortMapping with a 3600s lease and renews automatically.")
                        .font(.system(size: 12))
                        .foregroundStyle(JPTheme.textSecondary)
                }
            }
            .tint(JPTheme.accent)

            Toggle(isOn: Binding(
                get: { client.settings.udpEnabled },
                set: { value in
                    client.settings.udpEnabled = value
                    _ = Task { await client.toggleUPnP(enabled: client.settings.upnpEnabled, udpEnabled: value) }
                }
            )) {
                VStack(alignment: .leading, spacing: 3) {
                    Text("Also map UDP")
                        .font(.system(size: 14, weight: .semibold))
                    Text("OFF by default. Adds a UDP mapping alongside TCP \(client.settings.port).")
                        .font(.system(size: 12))
                        .foregroundStyle(JPTheme.textSecondary)
                }
            }
            .tint(JPTheme.accent)

            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text("Gateway hint (optional)")
                        .font(.system(size: 12))
                        .foregroundStyle(JPTheme.textMuted)
                    TextField("Router address or hostname", text: $gatewayDraft)
                        .textFieldStyle(.plain)
                        .foregroundStyle(JPTheme.textPrimary)
                        .autocorrectionDisabled()
                        .textInputAutocapitalization(.never)
                        .jpTabular(14, weight: .medium)
                }
                Spacer()
                Button("Save") {
                    client.settings.gatewayHint = gatewayDraft.trimmingCharacters(in: .whitespacesAndNewlines)
                    persist()
                }
                .foregroundStyle(JPTheme.highlight)
            }

            // Primary entry point for the Manual Port Forwarding Guide.
            Button {
                showManualGuide = true
            } label: {
                HStack(spacing: 10) {
                    Image(systemName: "router")
                        .foregroundStyle(JPTheme.highlight)
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Manual Setup Guide")
                            .font(.system(size: 14, weight: .semibold))
                            .foregroundStyle(JPTheme.textPrimary)
                        Text("Step-by-step port forwarding when UPnP fails, times out, or is disabled")
                            .font(.system(size: 12))
                            .foregroundStyle(JPTheme.textSecondary)
                    }
                    Spacer()
                    Image(systemName: "chevron.right")
                        .font(.system(size: 12, weight: .semibold))
                        .foregroundStyle(JPTheme.textMuted)
                }
                .padding(14)
                .background(JPTheme.canvas.opacity(0.55))
                .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                .overlay(
                    RoundedRectangle(cornerRadius: 12, style: .continuous)
                        .stroke(upnpFailureActive ? JPTheme.highlight.opacity(0.6) : JPTheme.hairline,
                                lineWidth: 1)
                )
            }
            .accessibilityLabel("Manual Setup Guide for port forwarding")

            if upnpFailureActive {
                Button("View UPnP fallback guide") {
                    showManualGuide = true
                }
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(JPTheme.highlight)
            }
        }
        .padding(18)
        .jpCard()
    }

    private var remoteAccessSection: some View {
        VStack(alignment: .leading, spacing: 12) {
            SectionTitle(title: "WAN / Remote Endpoint")
            Text("LAN-first failover: the app tries the local console address first, then the UPnP WAN address only when mapping succeeded. Pairing token and HMAC-SHA256 signing are mandatory on every request.")
                .font(.system(size: 12))
                .foregroundStyle(JPTheme.textSecondary)
                .fixedSize(horizontal: false, vertical: true)

            HStack {
                LabeledNumberField(title: "Port", text: $portDraft, placeholder: "49026")
                Spacer()
                Button("Apply") {
                    if let port = Int(portDraft), (1...65535).contains(port) {
                        client.settings.port = port
                        persist()
                    }
                }
                .foregroundStyle(JPTheme.highlight)
            }

            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text("Remote / WAN address")
                        .font(.system(size: 12))
                        .foregroundStyle(JPTheme.textMuted)
                    TextField("Public hostname or address", text: $wanHostDraft)
                        .textFieldStyle(.plain)
                        .foregroundStyle(JPTheme.textPrimary)
                        .autocorrectionDisabled()
                        .textInputAutocapitalization(.never)
                        .jpTabular(14, weight: .medium)
                }
                Spacer()
                Button("Save") {
                    client.settings.wanHost = wanHostDraft.trimmingCharacters(in: .whitespacesAndNewlines)
                    persist()
                }
                .foregroundStyle(JPTheme.highlight)
            }

            if let notice = savedNotice {
                Text(notice)
                    .font(.system(size: 12))
                    .foregroundStyle(JPTheme.highlight)
                    .transition(.opacity)
            }
        }
        .padding(18)
        .jpCard()
    }

    private var pairingSection: some View {
        VStack(alignment: .leading, spacing: 12) {
            SectionTitle(title: "Pairing & Security")
            Text("Paste the pairing token generated by jailpaniond (0600 on the console). It is stored in the iOS Keychain and used to sign every request with HMAC-SHA256; no token is hardcoded.")
                .font(.system(size: 12))
                .foregroundStyle(JPTheme.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
            SecureField("Pairing token", text: $pairingDraft)
                .textFieldStyle(.plain)
                .foregroundStyle(JPTheme.textPrimary)
                .font(.system(size: 13, weight: .medium).monospacedDigit())
                .padding(12)
                .jpCard()
            HStack {
                Button("Save token") {
                    client.updatePairingToken(pairingDraft)
                    Task { await client.refreshAll() }
                }
                .foregroundStyle(JPTheme.highlight)
                Spacer()
                Button("Clear token", role: .destructive) { showEraseConfirmation = true }
                    .font(.system(size: 13))
            }
        }
        .padding(18)
        .jpCard()
    }

    private var socialSection: some View {
        VStack(alignment: .leading, spacing: 14) {
            SectionTitle(title: "Social / Messaging Bridge", trailing: client.settings.socialEnabled ? "ON" : "OFF")

            HStack(spacing: 10) {
                Image(systemName: "shield.lefthalf.filled")
                    .foregroundStyle(JPTheme.highlight)
                Text("DEFAULT OFF. Zero external traffic until you enable a bridge and provide an endpoint and Keychain token. DMs are strictly 1:1 and group DMs; servers/guilds, channel lists, forums, and announcements are excluded.")
                    .font(.system(size: 12))
                    .foregroundStyle(JPTheme.textSecondary)
                    .fixedSize(horizontal: false, vertical: true)
            }

            Toggle(isOn: Binding(
                get: { client.settings.socialEnabled },
                set: { value in
                    if value { showToSAcceptance = true }
                    else {
                        client.settings.socialEnabled = false
                        client.socialStatus = SocialStatus(enabled: false,
                                                           bridge: client.settings.bridgeMode.rawValue,
                                                           defaultMode: "OFF",
                                                           tosRiskNotice: SocialBridgePolicy.tosRiskNotice)
                    }
                }
            )) {
                Text("Enable external bridge")
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(JPTheme.textPrimary)
            }
            .tint(JPTheme.accent)

            Text("Bridge selector")
                .font(.system(size: 12))
                .foregroundStyle(JPTheme.textMuted)
            ForEach(BridgeMode.allCases) { mode in
                Button {
                    client.settings.bridgeMode = mode
                } label: {
                    HStack(alignment: .top, spacing: 10) {
                        Image(systemName: client.settings.bridgeMode == mode
                              ? "checkmark.circle.fill" : "circle")
                            .foregroundStyle(client.settings.bridgeMode == mode
                                             ? JPTheme.highlight : JPTheme.textMuted)
                        VStack(alignment: .leading, spacing: 3) {
                            Text(mode.rawValue)
                                .font(.system(size: 13, weight: .semibold))
                                .foregroundStyle(JPTheme.textPrimary)
                            Text(mode.summary)
                                .font(.system(size: 12))
                                .foregroundStyle(JPTheme.textSecondary)
                        }
                        Spacer()
                    }
                    .padding(12)
                    .background(mode == client.settings.bridgeMode
                                ? JPTheme.accent.opacity(0.16) : JPTheme.canvas.opacity(0.5))
                    .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                }
                .buttonStyle(.plain)
            }

            VStack(alignment: .leading, spacing: 4) {
                Text("Bridge endpoint")
                    .font(.system(size: 12))
                    .foregroundStyle(JPTheme.textMuted)
                TextField("https://relay.example.invalid", text: $socialEndpointDraft)
                    .textFieldStyle(.plain)
                    .foregroundStyle(JPTheme.textPrimary)
                    .autocorrectionDisabled()
                    .textInputAutocapitalization(.never)
                    .jpTabular(13, weight: .medium)
            }
            SecureField("Bridge token (Keychain)", text: $socialTokenDraft)
                .textFieldStyle(.plain)
                .foregroundStyle(JPTheme.textPrimary)
                .font(.system(size: 13).monospacedDigit())
                .padding(12)
                .jpCard()
            HStack {
                Button("Save bridge settings") {
                    client.settings.socialEndpoint = socialEndpointDraft.trimmingCharacters(in: .whitespacesAndNewlines)
                    client.updateSocialToken(socialTokenDraft)
                    persist()
                }
                .foregroundStyle(JPTheme.highlight)
                Spacer()
                Button("Reconnect / health") {
                    Task { await client.reconnectSocialBridge() }
                }
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(JPTheme.highlight)
            }

            Text(SocialBridgePolicy.tosRiskNotice)
                .font(.system(size: 11))
                .foregroundStyle(JPTheme.textMuted)
                .fixedSize(horizontal: false, vertical: true)
                .padding(12)
                .jpCard()
        }
        .padding(18)
        .jpCard()
    }

    private var diagnosticsSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            SectionTitle(title: "Diagnostics")
            DiagnosticRow(label: "UPnP state", value: client.upnpStatus.state)
            DiagnosticRow(label: "HTTP status", value: client.upnpStatus.httpStatus == 0
                          ? "—" : String(client.upnpStatus.httpStatus))
            DiagnosticRow(label: "SOAP fault", value: client.upnpStatus.soapFaultCode.isEmpty
                          ? "—" : "\(client.upnpStatus.soapFaultCode) \(client.upnpStatus.soapFaultString)")
            DiagnosticRow(label: "Gateway hint", value: client.upnpStatus.gatewayHint.isEmpty
                          ? "—" : client.upnpStatus.gatewayHint)
            DiagnosticRow(label: "External IP", value: client.upnpStatus.externalIP.isEmpty
                          ? "—" : client.upnpStatus.externalIP)
            DiagnosticRow(label: "Bridge health", value: client.socialStatus.health?.bridge ?? "disabled")
            if let error = client.lastError {
                Text("Last error: \(error)")
                    .font(.system(size: 12))
                    .foregroundStyle(JPTheme.highlight)
                    .fixedSize(horizontal: false, vertical: true)
            }
            HStack(spacing: 14) {
                Button("Refresh state") { Task { await client.refreshAll() } }
                    .foregroundStyle(JPTheme.highlight)
                Button("Open manual guide") { showManualGuide = true }
                    .foregroundStyle(JPTheme.highlight)
            }
            .font(.system(size: 13, weight: .semibold))
        }
        .padding(18)
        .jpCard()
    }

    private var mockSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            SectionTitle(title: "Mock Fixtures", trailing: client.mockMode ? "ON" : "OFF")
            Toggle("Use offline mock daemon", isOn: Binding(
                get: { client.mockMode },
                set: { value in
                    client.mockMode = value
                    if value { client.applyMock() }
                    else { Task { await client.refreshAll() } }
                }
            ))
            .tint(JPTheme.accent)
            if client.mockMode {
                Picker("Scenario", selection: $client.mockScenario) {
                    ForEach(MockScenario.allCases) { scenario in
                        Text(scenario.rawValue).tag(scenario)
                    }
                }
                .pickerStyle(.segmented)
                .onChange(of: client.mockScenario) { _, _ in client.applyMock() }
                Text("Mock fixtures include an UPnP error and timeout scenario to preview the automatic Manual Setup Guide fallback.")
                    .font(.system(size: 12))
                    .foregroundStyle(JPTheme.textMuted)
            }
        }
        .padding(18)
        .jpCard()
    }

    private func persist() {
        savedNotice = "Settings saved"
        Task {
            await client.refreshAll()
            try? await Task.sleep(nanoseconds: 1_600_000_000)
            savedNotice = nil
        }
    }
}

struct DiagnosticRow: View {
    let label: String
    let value: String

    var body: some View {
        HStack {
            Text(label)
                .font(.system(size: 13))
                .foregroundStyle(JPTheme.textSecondary)
            Spacer()
            Text(value)
                .font(.system(size: 13, weight: .medium).monospacedDigit())
                .foregroundStyle(JPTheme.textPrimary)
                .lineLimit(2)
                .multilineTextAlignment(.trailing)
        }
    }
}

struct LabeledNumberField: View {
    let title: String
    @Binding var text: String
    let placeholder: String

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title)
                .font(.system(size: 12))
                .foregroundStyle(JPTheme.textMuted)
            TextField(placeholder, text: $text)
                .keyboardType(.numberPad)
                .textFieldStyle(.plain)
                .foregroundStyle(JPTheme.textPrimary)
                .frame(width: 120)
                .jpTabular(14, weight: .medium)
        }
    }
}
