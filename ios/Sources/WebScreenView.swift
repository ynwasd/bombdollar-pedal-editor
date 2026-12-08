// SPDX-FileCopyrightText: 2026 Steve Barry / BombDollar
// SPDX-License-Identifier: MIT

import SwiftUI
import WebKit

/// Full-screen WKWebView hosting the self-contained Hothouse Live Screen HTML
/// and bridging it directly to native Apple CoreMIDI.
struct WebScreenView: UIViewRepresentable {
    func makeCoordinator() -> Coordinator {
        Coordinator()
    }

    func makeUIView(context: Context) -> WKWebView {
        let config = WKWebViewConfiguration()
        config.defaultWebpagePreferences.allowsContentJavaScript = true
        config.userContentController.add(context.coordinator, name: "nativeMidi")

        let webView = WKWebView(frame: .zero, configuration: config)
        webView.navigationDelegate = context.coordinator
#if BOMBDOLLAR_PUBLIC_EDITOR
        webView.uiDelegate = context.coordinator
#endif
        webView.isOpaque = false
        let bg = UIColor(red: 12.0 / 255.0, green: 13.0 / 255.0, blue: 16.0 / 255.0, alpha: 1.0)
        webView.backgroundColor = bg
        webView.scrollView.backgroundColor = bg
        webView.scrollView.bounces = true
        webView.scrollView.contentInsetAdjustmentBehavior = .never

        context.coordinator.attach(webView: webView)

        if let url = Bundle.main.url(forResource: "hothouse-screen", withExtension: "html") {
            webView.loadFileURL(url, allowingReadAccessTo: url.deletingLastPathComponent())
        }
        return webView
    }

    func updateUIView(_ uiView: WKWebView, context: Context) {}

    static func dismantleUIView(_ uiView: WKWebView, coordinator: Coordinator) {
        uiView.configuration.userContentController.removeScriptMessageHandler(forName: "nativeMidi")
        coordinator.stop()
    }

    final class Coordinator: NSObject, WKScriptMessageHandler, WKNavigationDelegate, WKUIDelegate {
        private weak var webView: WKWebView?
        private let midi = CoreMidiBridge()
        private var pageLoaded = false

        func attach(webView: WKWebView) {
            self.webView = webView
            midi.onStatusChange = { [weak self] connected, name in
                self?.pushStatus(connected: connected, name: name)
            }
            midi.onMidiBatch = { [weak self] batch in
                self?.pushBatch(batch)
            }
            midi.start()
        }

        func stop() {
            midi.stop()
        }

        func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
            pageLoaded = true
            pushStatus(connected: midi.isConnected, name: midi.deviceName)
            if midi.isConnected {
                midi.send(bytes: [0xBF, 118, 1])
            }
        }

#if BOMBDOLLAR_PUBLIC_EDITOR
        // Links marked for a new tab leave the MIDI view in place.
        func webView(_ webView: WKWebView, createWebViewWith configuration: WKWebViewConfiguration,
                     for navigationAction: WKNavigationAction, windowFeatures: WKWindowFeatures) -> WKWebView? {
            guard let url = navigationAction.request.url else { return nil }
            if url == URL(string: "https://bombdollar.com/") {
                UIApplication.shared.open(url)
            } else if let guide = Bundle.main.url(forResource: "hothouse-control-guide", withExtension: "pdf"),
                      url == guide, let presenter = webView.window?.rootViewController {
                let share = UIActivityViewController(activityItems: [guide], applicationActivities: nil)
                share.popoverPresentationController?.sourceView = webView
                share.popoverPresentationController?.sourceRect = CGRect(
                    x: webView.bounds.midX, y: webView.bounds.midY, width: 1, height: 1
                )
                presenter.present(share, animated: true)
            }
            return nil
        }
#endif

        func userContentController(_ userContentController: WKUserContentController, didReceive message: WKScriptMessage) {
            guard let body = message.body as? [String: Any],
                  let action = body["action"] as? String else { return }
            if action == "reconnect" {
                midi.reconnect()
            } else if action == "send", let bytes = body["bytes"] as? [Int] {
                midi.send(bytes: bytes)
            }
        }

        private func pushStatus(connected: Bool, name: String) {
            guard pageLoaded, let webView else { return }
            let escaped = name
                .replacingOccurrences(of: "\\", with: "\\\\")
                .replacingOccurrences(of: "'", with: "\\'")
                .replacingOccurrences(of: "\n", with: " ")
            let js = "window.__nativeMidiStatus && window.__nativeMidiStatus(\(connected ? "true" : "false"), '\(escaped)');"
            webView.evaluateJavaScript(js, completionHandler: nil)
        }

        private func pushBatch(_ batch: [[Int]]) {
            guard pageLoaded, let webView else { return }
            let encoded = batch.map { "[\($0[0]),\($0[1]),\($0[2])]" }.joined(separator: ",")
            let js = "window.__nativeMidiBatch && window.__nativeMidiBatch([\(encoded)]);"
            webView.evaluateJavaScript(js, completionHandler: nil)
        }
    }
}
