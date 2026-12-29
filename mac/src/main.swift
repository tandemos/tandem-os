// Tandem on a Mac with Apple silicon: Tandem's own ARM64 kernel, on the real processor, in a window, by way of Apple's Virtualization framework.
import Cocoa
import Virtualization

final class App: NSObject, NSApplicationDelegate, VZVirtualMachineDelegate, NSWindowDelegate {
    var vm: VZVirtualMachine!, window: NSWindow!, view: VZVirtualMachineView!, serial: FileHandle?
    let env = ProcessInfo.processInfo.environment
    func fail(_ s: String) -> Never { if env["TANDEM_SHOT"] != nil { print("FAIL \(s)"); exit(1) }; let a = NSAlert(); a.messageText = "Tandem can't start"; a.informativeText = s; a.runModal(); exit(1) }
    var home: URL { if let h = env["TANDEM_HOME"] { return URL(fileURLWithPath: h) }; return FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("Tandem OS") }

    /// The disk Tandem lives on: a copy of the one in the app, so it can keep things. A newer app brings a newer disk.
    func disk() throws -> URL {
        let f = FileManager.default; try f.createDirectory(at: home, withIntermediateDirectories: true); let to = home.appendingPathComponent("tandem.img"), mark = home.appendingPathComponent("version"); let from = env["TANDEM_IMAGE"].map { URL(fileURLWithPath: $0) } ?? Bundle.main.resourceURL!.appendingPathComponent("tandem.img")
        let v = (Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String) ?? "test"; if !f.fileExists(atPath: to.path) || (try? String(contentsOf: mark, encoding: .utf8)) != v { try? f.removeItem(at: to); try f.copyItem(at: from, to: to); try v.write(to: mark, atomically: true, encoding: .utf8) }
        return to
    }
    func machine() throws -> VZVirtualMachineConfiguration {
        let c = VZVirtualMachineConfiguration(); c.cpuCount = min(max(2, ProcessInfo.processInfo.processorCount / 2), VZVirtualMachineConfiguration.maximumAllowedCPUCount); c.memorySize = min(max(ProcessInfo.processInfo.physicalMemory / 4, 2 << 30), 4 << 30)
        let image = try disk(); let vars = home.appendingPathComponent("firmware"); let boot = VZEFIBootLoader(); boot.variableStore = FileManager.default.fileExists(atPath: vars.path) ? VZEFIVariableStore(url: vars) : try VZEFIVariableStore(creatingVariableStoreAt: vars); c.bootLoader = boot
        let p = VZGenericPlatformConfiguration(); let id = home.appendingPathComponent("machine"); if let d = try? Data(contentsOf: id), let m = VZGenericMachineIdentifier(dataRepresentation: d) { p.machineIdentifier = m } else { try p.machineIdentifier.dataRepresentation.write(to: id) }; c.platform = p
        let stick = VZUSBMassStorageDeviceConfiguration(attachment: try VZDiskImageStorageDeviceAttachment(url: image, readOnly: false)); c.storageDevices = [stick]
        let g = VZVirtioGraphicsDeviceConfiguration(); g.scanouts = [VZVirtioGraphicsScanoutConfiguration(widthInPixels: 1280, heightInPixels: 800)]; c.graphicsDevices = [g]
        c.keyboards = [VZUSBKeyboardConfiguration()]; c.pointingDevices = [VZUSBScreenCoordinatePointingDeviceConfiguration()]; c.entropyDevices = [VZVirtioEntropyDeviceConfiguration()]
        let n = VZVirtioNetworkDeviceConfiguration(); n.attachment = VZNATNetworkDeviceAttachment(); c.networkDevices = [n]
        let s = VZVirtioConsoleDeviceSerialPortConfiguration(); s.attachment = VZFileHandleSerialPortAttachment(fileHandleForReading: nil, fileHandleForWriting: env["TANDEM_SHOT"] != nil ? FileHandle.standardOutput : FileHandle(forWritingAtPath: "/dev/null")); c.serialPorts = [s]
        try c.validate(); return c
    }
    func applicationDidFinishLaunching(_ n: Notification) {
        guard VZVirtualMachine.isSupported else { fail("This Mac can't run virtual machines.") }
        do { vm = VZVirtualMachine(configuration: try machine()) } catch { fail(error.localizedDescription) }
        vm.delegate = self; view = VZVirtualMachineView(); view.virtualMachine = vm; view.capturesSystemKeys = false; if #available(macOS 14.0, *) { view.automaticallyReconfiguresDisplay = false }
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1280, height: 800), styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered, defer: false); window.title = "Tandem OS"; window.contentAspectRatio = NSSize(width: 1280, height: 800); window.contentView = view; window.delegate = self; window.isReleasedWhenClosed = false
        if env["TANDEM_SHOT"] == nil { window.center(); window.makeKeyAndOrderFront(nil); NSApp.activate(ignoringOtherApps: true); window.makeFirstResponder(view) } else { window.setFrameOrigin(NSPoint(x: -3000, y: -3000)); window.orderBack(nil) }
        vm.start { r in if case .failure(let e) = r { self.fail(e.localizedDescription) } }
        if let d = env["TANDEM_DO"] { act(d.split(separator: ";").map(String.init)) }
        if let s = env["TANDEM_SHOT"] { let t = Double(env["TANDEM_WAIT"] ?? "20")!; DispatchQueue.main.asyncAfter(deadline: .now() + t) { let b = self.view.bitmapImageRepForCachingDisplay(in: self.view.bounds)!; self.view.cacheDisplay(in: self.view.bounds, to: b); try? b.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: s)); print("state \(self.vm.state.rawValue)"); exit(0) } }
    }
    /// For tests: "click X Y" and "drag X Y X Y" in Tandem's own pixels, "type words", "enter", "wait SECONDS", separated by ";"
    func act(_ l: [String]) {
        guard let c = l.first else { return }; let rest = Array(l.dropFirst()); var later = 0.4; let w = c.split(separator: " ", maxSplits: 1).map(String.init); let n = window.windowNumber
        func mouse(_ t: NSEvent.EventType, _ p: NSPoint) { if let e = NSEvent.mouseEvent(with: t, location: p, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: n, context: nil, eventNumber: 0, clickCount: 1, pressure: t == .leftMouseDown ? 1 : 0) { switch t { case .leftMouseDown: view.mouseDown(with: e); case .leftMouseUp: view.mouseUp(with: e); case .leftMouseDragged: view.mouseDragged(with: e); default: view.mouseMoved(with: e) } } }
        func key(_ ch: Character) { let codes: [Character: UInt16] = ["a": 0, "s": 1, "d": 2, "f": 3, "h": 4, "g": 5, "z": 6, "x": 7, "c": 8, "v": 9, "b": 11, "q": 12, "w": 13, "e": 14, "r": 15, "y": 16, "t": 17, "1": 18, "2": 19, "3": 20, "4": 21, "6": 22, "5": 23, "9": 25, "7": 26, "-": 27, "8": 28, "0": 29, "o": 31, "u": 32, "i": 34, "p": 35, "\r": 36, "l": 37, "j": 38, "k": 40, ",": 43, "/": 44, "n": 45, "m": 46, ".": 47, " ": 49]; guard let k = codes[ch] else { return }
            for t in [NSEvent.EventType.keyDown, .keyUp] { if let e = NSEvent.keyEvent(with: t, location: .zero, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: n, context: nil, characters: String(ch), charactersIgnoringModifiers: String(ch), isARepeat: false, keyCode: k) { if t == .keyDown { view.keyDown(with: e) } else { view.keyUp(with: e) } } } }
        switch w[0] { case "click": let q = w[1].split(separator: " ").map { Double($0)! }; let p = NSPoint(x: q[0], y: 800 - q[1]); mouse(.mouseMoved, p); DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { mouse(.leftMouseDown, p); DispatchQueue.main.asyncAfter(deadline: .now() + 0.1) { mouse(.leftMouseUp, p) } }; later = 0.8
        case "drag": let q = w[1].split(separator: " ").map { Double($0)! }; let p = NSPoint(x: q[0], y: 800 - q[1]), r = NSPoint(x: q[2], y: 800 - q[3]); mouse(.mouseMoved, p); func at(_ t: Double, _ f: @escaping () -> Void) { DispatchQueue.main.asyncAfter(deadline: .now() + t, execute: f) }; at(0.2) { mouse(.leftMouseDown, p) }; for i in 1...10 { at(0.3 + Double(i) * 0.05) { mouse(.leftMouseDragged, NSPoint(x: p.x + (r.x - p.x) * Double(i) / 10, y: p.y + (r.y - p.y) * Double(i) / 10)) } }; at(1.0) { mouse(.leftMouseUp, r) }; later = 1.4
        case "type": for (i, ch) in w[1].enumerated() { DispatchQueue.main.asyncAfter(deadline: .now() + Double(i) * 0.06) { key(ch) } }; later = Double(w[1].count) * 0.06 + 0.3
        case "enter": key("\r"); case "wait": later = Double(w[1])!; default: break }
        DispatchQueue.main.asyncAfter(deadline: .now() + later) { self.act(rest) }
    }
    func guestDidStop(_ v: VZVirtualMachine) { NSApp.terminate(nil) }
    func virtualMachine(_ v: VZVirtualMachine, didStopWithError e: Error) { fail(e.localizedDescription) }
    func windowShouldClose(_ w: NSWindow) -> Bool { NSApp.terminate(nil); return false }
    func applicationShouldTerminateAfterLastWindowClosed(_ a: NSApplication) -> Bool { true }
}
let app = NSApplication.shared, me = App(); app.delegate = me; app.setActivationPolicy(ProcessInfo.processInfo.environment["TANDEM_SHOT"] == nil ? .regular : .accessory)
let bar = NSMenu(), item = NSMenuItem(), menu = NSMenu(); menu.addItem(withTitle: "Quit Tandem OS", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q"); item.submenu = menu; bar.addItem(item); app.mainMenu = bar
app.run()
