import SwiftUI
import UniformTypeIdentifiers

struct ExploreView: View {
    @ObservedObject var client: APIClient
    @State private var showImporter = false
    @State private var statusMessage: String? = nil

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    VStack(alignment: .leading, spacing: 8) {
                        Text("Explore")
                            .font(.system(size: 26, weight: .bold))
                            .foregroundStyle(JPTheme.textPrimary)
                        Text("Queue local packages, browse captures, and back up saves. Package installation requires explicit confirmation and SHA-256 verification.")
                            .font(.system(size: 13))
                            .foregroundStyle(JPTheme.textSecondary)
                            .fixedSize(horizontal: false, vertical: true)
                    }

                    Button {
                        showImporter = true
                    } label: {
                        HStack(spacing: 12) {
                            Image(systemName: "square.and.arrow.up.on.square")
                                .font(.system(size: 20))
                                .foregroundStyle(JPTheme.highlight)
                            VStack(alignment: .leading, spacing: 3) {
                                Text("Queue a .pkg from Files")
                                    .font(.system(size: 14, weight: .semibold))
                                    .foregroundStyle(JPTheme.textPrimary)
                                Text("Signed POST /v1/pkg/queue · SHA-256 recorded")
                                    .font(.system(size: 12))
                                    .foregroundStyle(JPTheme.textSecondary)
                            }
                            Spacer()
                            Image(systemName: "chevron.right")
                                .foregroundStyle(JPTheme.textMuted)
                        }
                        .padding(16)
                        .jpCard(elevated: true)
                    }

                    if let statusMessage {
                        Text(statusMessage)
                            .font(.system(size: 13))
                            .foregroundStyle(JPTheme.highlight)
                    }

                    VStack(alignment: .leading, spacing: 12) {
                        SectionTitle(title: "PKG Queue", trailing: "\(client.queue.count)")
                        if client.queue.isEmpty {
                            Text("No packages queued.")
                                .font(.system(size: 13))
                                .foregroundStyle(JPTheme.textMuted)
                                .padding(14)
                                .jpCard()
                        } else {
                            ForEach(client.queue) { item in
                                VStack(alignment: .leading, spacing: 6) {
                                    HStack {
                                        Text(item.filename)
                                            .font(.system(size: 14, weight: .semibold))
                                            .foregroundStyle(JPTheme.textPrimary)
                                        Spacer()
                                        Text(item.status)
                                            .font(.system(size: 12, weight: .medium))
                                            .foregroundStyle(JPTheme.highlight)
                                    }
                                    HStack {
                                        Text("\(formatBytes(item.receivedBytes)) / \(formatBytes(item.sizeBytes))")
                                            .jpTabular(12)
                                            .foregroundStyle(JPTheme.textSecondary)
                                        Spacer()
                                        Text("\(item.progressPercent)%")
                                            .jpTabular(12, weight: .semibold)
                                            .foregroundStyle(JPTheme.textPrimary)
                                    }
                                    ProgressView(value: Double(item.progressPercent) / 100)
                                        .tint(JPTheme.accent)
                                }
                                .padding(14)
                                .jpCard()
                            }
                        }
                    }

                    VStack(alignment: .leading, spacing: 12) {
                        SectionTitle(title: "Captures", trailing: "\(client.captures.items.count)")
                        if client.captures.items.isEmpty {
                            Text("No captures reported by the daemon.")
                                .font(.system(size: 13))
                                .foregroundStyle(JPTheme.textMuted)
                                .padding(14)
                                .jpCard()
                        } else {
                            ForEach(client.captures.items) { item in
                                HStack {
                                    Image(systemName: item.kind == "clip" ? "film" : "photo")
                                        .foregroundStyle(JPTheme.highlight)
                                    VStack(alignment: .leading, spacing: 3) {
                                        Text(item.filename)
                                            .font(.system(size: 13, weight: .medium))
                                            .foregroundStyle(JPTheme.textPrimary)
                                        Text(item.createdAt)
                                            .font(.system(size: 11).monospacedDigit())
                                            .foregroundStyle(JPTheme.textMuted)
                                    }
                                    Spacer()
                                    Text(formatBytes(item.sizeBytes))
                                        .jpTabular(12)
                                        .foregroundStyle(JPTheme.textSecondary)
                                }
                                .padding(12)
                                .jpCard()
                            }
                        }
                    }
                }
                .padding(.horizontal, 20)
                .padding(.vertical, 16)
                .padding(.bottom, 32)
            }
            .background(JPTheme.canvas)
            .navigationTitle("Explore")
            .fileImporter(isPresented: $showImporter,
                          allowedContentTypes: [UTType(filenameExtension: "pkg") ?? .data],
                          allowsMultipleSelection: false) { result in
                switch result {
                case .success(let urls):
                    guard let url = urls.first else { return }
                    Task {
                        do {
                            let accessing = url.startAccessingSecurityScopedResource()
                            defer { if accessing { url.stopAccessingSecurityScopedResource() } }
                            let data = try Data(contentsOf: url)
                            try await client.pushPackage(filename: url.lastPathComponent, data: data)
                            statusMessage = "Queued \(url.lastPathComponent)"
                        } catch {
                            statusMessage = "Queue failed: \(error.localizedDescription)"
                        }
                    }
                case .failure(let error):
                    statusMessage = "Import cancelled: \(error.localizedDescription)"
                }
            }
        }
    }
}
