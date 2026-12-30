import SwiftUI

struct LibraryView: View {
    @ObservedObject var client: APIClient
    @State private var searchText = ""

    private var filtered: [LibraryItem] {
        let items = client.library.items
        guard !searchText.isEmpty else { return items }
        return items.filter {
            $0.name.localizedCaseInsensitiveContains(searchText) ||
            $0.titleId.localizedCaseInsensitiveContains(searchText)
        }
    }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    storageCard
                    VStack(alignment: .leading, spacing: 12) {
                        SectionTitle(title: "Installed Titles", trailing: "\(filtered.count)")
                        ForEach(filtered) { item in
                            LibraryRow(item: item, client: client)
                        }
                    }
                    VStack(alignment: .leading, spacing: 12) {
                        SectionTitle(title: "Saves", trailing: "\(client.saves.items.count)")
                        ForEach(client.saves.items) { save in
                            HStack {
                                Image(systemName: "externaldrive")
                                    .foregroundStyle(JPTheme.highlight)
                                VStack(alignment: .leading, spacing: 3) {
                                    Text(save.titleId)
                                        .font(.system(size: 13, weight: .semibold).monospacedDigit())
                                        .foregroundStyle(JPTheme.textPrimary)
                                    Text("\(save.fileCount) files · \(formatBytes(save.sizeBytes))")
                                        .font(.system(size: 11))
                                        .foregroundStyle(JPTheme.textMuted)
                                }
                                Spacer()
                            }
                            .padding(12)
                            .jpCard()
                        }
                    }
                }
                .padding(.horizontal, 20)
                .padding(.vertical, 16)
                .padding(.bottom, 32)
            }
            .background(JPTheme.canvas)
            .navigationTitle("Library")
            .searchable(text: $searchText, prompt: "Search titles or ID")
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    TransportBadge(mode: client.transport, port: client.settings.port)
                }
            }
        }
    }

    private var storageCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            SectionTitle(title: "Storage", trailing: formatBytes(client.library.storage.usedBytes))
            ProgressView(value: client.library.storage.usedFraction)
                .tint(JPTheme.accent)
            HStack {
                Text("Used \(formatBytes(client.library.storage.usedBytes))")
                    .jpTabular(12)
                    .foregroundStyle(JPTheme.textSecondary)
                Spacer()
                Text("Free \(formatBytes(client.library.storage.freeBytes))")
                    .jpTabular(12)
                    .foregroundStyle(JPTheme.textSecondary)
            }
            if !client.library.readOnlyWarnings.isEmpty {
                Text("Read-only warnings: \(client.library.readOnlyWarnings.joined(separator: "; "))")
                    .font(.system(size: 11))
                    .foregroundStyle(JPTheme.highlight)
            }
        }
        .padding(18)
        .jpCard(elevated: true)
    }
}

private struct LibraryRow: View {
    let item: LibraryItem
    @ObservedObject var client: APIClient
    @State private var pressed = false

    var body: some View {
        HStack(spacing: 12) {
            RoundedRectangle(cornerRadius: 10, style: .continuous)
                .fill(JPTheme.cobaltGradient.opacity(0.22))
                .frame(width: 46, height: 46)
                .overlay(
                    Image(systemName: "square.grid.2x2")
                        .foregroundStyle(JPTheme.highlight)
                )
            VStack(alignment: .leading, spacing: 4) {
                Text(item.name)
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(JPTheme.textPrimary)
                HStack(spacing: 8) {
                    Text(item.titleId)
                        .font(.system(size: 11).monospacedDigit())
                        .foregroundStyle(JPTheme.textMuted)
                    Text(item.category)
                        .font(.system(size: 11))
                        .foregroundStyle(JPTheme.highlight)
                }
                Text("\(item.version) · \(formatBytes(item.sizeBytes))")
                    .jpTabular(11, weight: .regular)
                    .foregroundStyle(JPTheme.textSecondary)
            }
            Spacer()
            Menu {
                Button("Launch title") { Task { await client.launch(titleID: item.titleId) } }
                Button("Close title") { Task { await client.close(titleID: item.titleId) } }
            } label: {
                Image(systemName: "ellipsis.circle")
                    .foregroundStyle(JPTheme.textSecondary)
            }
        }
        .padding(14)
        .jpCard()
        .jpPressable($pressed)
        .onLongPressGesture(minimumDuration: 0.05, pressing: { pressed = $0 }) {}
    }
}
