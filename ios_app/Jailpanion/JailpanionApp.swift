import SwiftUI

@main
struct JailpanionApp: App {
    @StateObject private var client = APIClient()

    var body: some Scene {
        WindowGroup {
            RootTabView(client: client)
                .preferredColorScheme(.dark)
                .background(JPTheme.canvas.ignoresSafeArea())
                .statusBarHidden(false)
        }
    }
}
