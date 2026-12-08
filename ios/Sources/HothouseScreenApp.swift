// SPDX-FileCopyrightText: 2026 Steve Barry / BombDollar
// SPDX-License-Identifier: MIT

import SwiftUI
import UIKit

@main
struct HothouseScreenApp: App {
    @Environment(\.scenePhase) private var scenePhase

    var body: some Scene {
        WindowGroup {
            ZStack {
                Color(red: 12.0 / 255.0, green: 13.0 / 255.0, blue: 16.0 / 255.0)
                    .ignoresSafeArea()
                WebScreenView()
                    .ignoresSafeArea()
            }
            .preferredColorScheme(.dark)
            .onAppear {
                UIApplication.shared.isIdleTimerDisabled = true
            }
            .onChange(of: scenePhase) { newPhase in
                UIApplication.shared.isIdleTimerDisabled = (newPhase == .active)
            }
        }
    }
}
