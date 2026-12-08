// SPDX-FileCopyrightText: 2026 Steve Barry / BombDollar
// SPDX-License-Identifier: MIT

import CoreMIDI
import Foundation

/// Native Apple CoreMIDI USB bridge for BombDollar Hothouse / FunBox pedals.
/// Auto-connects on USB plug-in, receives Channel 16 telemetry batches, and sends
/// remote preset / slot / parameter commands back to the Daisy Seed.
final class CoreMidiBridge {
    var onStatusChange: ((Bool, String) -> Void)?
    var onMidiBatch: (([[Int]]) -> Void)?

    private var client = MIDIClientRef()
    private var inputPort = MIDIPortRef()
    private var outputPort = MIDIPortRef()
    private var connectedSource = MIDIEndpointRef()
    private var connectedDest = MIDIEndpointRef()
    private var isStarted = false

    private(set) var isConnected = false
    private(set) var deviceName = "Plug Hothouse into USB"

    deinit {
        stop()
    }

    func start() {
        guard !isStarted else {
            reconnect()
            return
        }

        let clientStatus = MIDIClientCreateWithBlock("com.bombdollar.hothousescreen.midi" as CFString, &client) { [weak self] notificationPtr in
            let msgID = notificationPtr.pointee.messageID
            if msgID == .msgSetupChanged || msgID == .msgObjectAdded || msgID == .msgObjectRemoved {
                DispatchQueue.main.async {
                    self?.reconnect()
                }
            }
        }
        guard clientStatus == noErr else {
            notifyStatus(false, "CoreMIDI could not start (\(clientStatus))")
            return
        }

        let inStatus = MIDIInputPortCreateWithProtocol(
            client,
            "Hothouse In" as CFString,
            ._1_0,
            &inputPort
        ) { [weak self] eventListPtr, _ in
            self?.handleEventList(eventListPtr)
        }
        guard inStatus == noErr else {
            notifyStatus(false, "CoreMIDI input port failed (\(inStatus))")
            return
        }

        let outStatus = MIDIOutputPortCreate(client, "Hothouse Out" as CFString, &outputPort)
        guard outStatus == noErr else {
            notifyStatus(false, "CoreMIDI output port failed (\(outStatus))")
            return
        }

        isStarted = true
        reconnect()
    }

    func stop() {
        if connectedSource != 0 && inputPort != 0 {
            MIDIPortDisconnectSource(inputPort, connectedSource)
            connectedSource = 0
        }
        if inputPort != 0 { MIDIPortDispose(inputPort); inputPort = 0 }
        if outputPort != 0 { MIDIPortDispose(outputPort); outputPort = 0 }
        if client != 0 { MIDIClientDispose(client); client = 0 }
        isStarted = false
        connectedDest = 0
        isConnected = false
    }

    func reconnect() {
        guard isStarted else {
            start()
            return
        }

        if connectedSource != 0 {
            MIDIPortDisconnectSource(inputPort, connectedSource)
            connectedSource = 0
        }
        connectedDest = 0

        let src = pickEndpoint(isSource: true)
        let dst = pickEndpoint(isSource: false)

        if let src = src {
            let status = MIDIPortConnectSource(inputPort, src.ref, nil)
            if status == noErr {
                connectedSource = src.ref
                connectedDest = dst?.ref ?? 0
                notifyStatus(true, src.name)
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { [weak self] in
                    self?.send(bytes: [0xBF, 118, 1]) // Request full state sync
                }
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { [weak self] in
                    self?.send(bytes: [0xBF, 118, 1])
                }
                return
            }
            notifyStatus(false, "MIDI connect error (\(status))")
            return
        }

        let totalSrc = MIDIGetNumberOfSources()
        let totalDst = MIDIGetNumberOfDestinations()
        notifyStatus(false, "No USB MIDI pedal (\(totalSrc) in / \(totalDst) out)")
    }

    func send(bytes: [Int]) {
        guard isStarted, connectedDest != 0, bytes.count >= 2 else { return }
        let s = UInt32(bytes[0] & 0xFF)
        let d0 = UInt32(bytes[1] & 0x7F)
        let d1 = UInt32((bytes.count >= 3 ? bytes[2] : 0) & 0x7F)
        // MIDI 1.0 Channel Voice UMP word (message type 0x2, group 0)
        let word: UInt32 = (0x2 << 28) | (s << 16) | (d0 << 8) | d1

        var list = MIDIEventList()
        var packet = MIDIEventListInit(&list, ._1_0)
        let words = [word]
        words.withUnsafeBufferPointer { buf in
            if let base = buf.baseAddress {
                packet = MIDIEventListAdd(&list, MemoryLayout<MIDIEventList>.size, packet, 0, 1, base)
            }
        }
        MIDISendEventList(outputPort, connectedDest, &list)
    }

    private func handleEventList(_ listPtr: UnsafePointer<MIDIEventList>) {
        var batch: [[Int]] = []
        listPtr.unsafeSequence().forEach { packetPtr in
            let words = MIDIEventPacket.WordCollection(packetPtr)
            for word in words {
                let msgType = (word >> 28) & 0x0F
                if msgType == 0x2 {
                    let status = Int((word >> 16) & 0xFF)
                    let d0 = Int((word >> 8) & 0x7F)
                    let d1 = Int(word & 0x7F)
                    batch.append([status, d0, d1])
                }
            }
        }
        guard !batch.isEmpty else { return }
        DispatchQueue.main.async { [weak self] in
            self?.onMidiBatch?(batch)
        }
    }

    private struct EndpointMatch {
        let ref: MIDIEndpointRef
        let name: String
        let score: Int
    }

    private func pickEndpoint(isSource: Bool) -> EndpointMatch? {
        let count = isSource ? MIDIGetNumberOfSources() : MIDIGetNumberOfDestinations()
        var best: EndpointMatch?
        for i in 0..<count {
            let ref = isSource ? MIDIGetSource(i) : MIDIGetDestination(i)
            guard ref != 0 else { continue }
            let name = endpointName(ref)
            let lower = name.lowercased()
            // Skip Apple's virtual network MIDI session unless nothing else is available
            if lower.contains("network") || lower.contains("session") { continue }

            var score = 10
            if lower.contains("daisy") || lower.contains("seed") ||
               lower.contains("hothouse") || lower.contains("funbox") ||
               lower.contains("bombdollar") || lower.contains("electrosmith") {
                score = 100
            }
            if best == nil || score > best!.score {
                best = EndpointMatch(ref: ref, name: name.isEmpty ? "USB MIDI Pedal" : name, score: score)
            }
        }
        return best
    }

    private func endpointName(_ ref: MIDIEndpointRef) -> String {
        var displayName: Unmanaged<CFString>?
        if MIDIObjectGetStringProperty(ref, kMIDIPropertyDisplayName, &displayName) == noErr,
           let cf = displayName?.takeRetainedValue() {
            return cf as String
        }
        var name: Unmanaged<CFString>?
        if MIDIObjectGetStringProperty(ref, kMIDIPropertyName, &name) == noErr,
           let cf = name?.takeRetainedValue() {
            return cf as String
        }
        return ""
    }

    private func notifyStatus(_ connected: Bool, _ name: String) {
        isConnected = connected
        deviceName = name
        DispatchQueue.main.async { [weak self] in
            self?.onStatusChange?(connected, name)
        }
    }
}
