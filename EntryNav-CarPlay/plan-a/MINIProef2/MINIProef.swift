import SwiftUI
import UIKit
import QuartzCore
import AVFoundation
import MediaPlayer

@main
struct MINIProefApp: App {
    @StateObject private var player = TestPlayer()
    var body: some Scene {
        WindowGroup { Dashboard().environmentObject(player) }
    }
}

enum Action: String {
    case play = "Start", pause = "Pauze", toggle = "Start/pauze"
    case next = "Volgende", previous = "Vorige", stop = "Stop"
}

final class TestPlayer: NSObject, ObservableObject {
    @Published private(set) var track = 0
    @Published private(set) var playing = false
    @Published private(set) var events: [String] = []
    @Published private(set) var output = ""
    @Published private(set) var received = 0
    private var audio: AVAudioPlayer?
    private let session = AVAudioSession.sharedInstance()
    private let info = MPNowPlayingInfoCenter.default()
    private var covers: [UIImage] = []
    @Published var targetFPS = 1
    @Published var map = true
    @Published var changeTitle = false
    @Published private(set) var frame: UIImage?
    @Published private(set) var running = false
    @Published private(set) var result = "Klaar voor 20 seconden"
    private var link: CADisplayLink?
    private var startTime = 0.0
    private var lastSlot = -1
    private var stamps: [Double] = []
    private var savedIdle = false
    private var lastReport = ""
    private var runName = ""
    private var currentTitle = ""
    var report: String { lastReport + "\n" + events.reversed().joined(separator: "\n") }
    var title: String { currentTitle.isEmpty ? (track == 0 ? "A · Eén lage toon" : "B · Twee hoge tonen") : currentTitle }
    var cover: UIImage? { frame ?? (covers.indices.contains(track) ? covers[track] : nil) }

    func begin() {
        guard !running else { return }
        frame = nil
        currentTitle = ""
        guard performAction(.play, preparing: true) else { result = "Geluid starten mislukt"; return }
        runName = "\(map ? "Kaart" : "Patroon") \(targetFPS) fps · " + (changeTitle ? "titel + hoes" : "alleen hoes")
        log(runName)
        savedIdle = UIApplication.shared.isIdleTimerDisabled
        UIApplication.shared.isIdleTimerDisabled = true
        stamps.removeAll(keepingCapacity: true)
        lastSlot = -1
        running = true
        lastReport = ""
        startTime = CACurrentMediaTime()
        let display = CADisplayLink(target: self, selector: #selector(tick(_:)))
        link = display
        display.add(to: .main, forMode: .common)
        tick(display)
    }

    @objc private func tick(_ display: CADisplayLink) {
        guard running, display === link else { return }
        let elapsed = CACurrentMediaTime() - startTime
        if elapsed >= 20 {
            finish("Klaar", duration: 20)
            audio?.pause()
            playing = false
            publish()
            return
        }
        let slot = Int(elapsed * Double(targetFPS))
        guard slot > lastSlot else { return }
        lastSlot = slot
        let n = stamps.count + 1
        frame = TestArt.render(number: n, elapsed: elapsed, map: map)
        currentTitle = map ? "Kaart" : "Patroon"
        if changeTitle { currentTitle += String(format: " %03d", n) }
        publish()
        let stamp = CACurrentMediaTime() - startTime
        guard stamp < 20 else {
            finish("Klaar", duration: 20)
            audio?.pause()
            playing = false
            publish()
            return
        }
        stamps.append(stamp)
        let fps = n > 1 ? Double(n - 1) / max(0.001, stamp - stamps[0]) : 0
        result = String(format: "%d s over · %d beelden · %.1f fps", 20 - Int(elapsed), n, fps)
    }

    private func finish(_ reason: String, duration: Double? = nil) {
        guard running else { return }
        link?.invalidate()
        link = nil
        UIApplication.shared.isIdleTimerDisabled = savedIdle
        running = false
        let seconds = duration ?? (CACurrentMediaTime() - startTime)
        let rate = Double(stamps.count) / max(0.001, seconds)
        result = duration == nil ? "Afgebroken · \(stamps.count) beelden" :
            String(format: "%d beelden · %.2f fps op iPhone", stamps.count, rate)
        let rows = stamps.enumerated().map { index, value in
            String(format: "%03d\t%.2f", index + 1, value * 1000)
        }
        lastReport = [runName, output, reason, result, "Beeld\tiOS publicatie (ms)"].joined(separator: "\n")
            + "\n" + rows.joined(separator: "\n") + "\n"
        log(reason + " · " + result)
    }

    func leaveScreen() {
        if running { suspend("App op achtergrond") }
    }
    override init() {
        super.init()
        for key in ["A", "B"] {
            guard let path = Bundle.main.path(forResource: key, ofType: "png"),
                  let image = UIImage(contentsOfFile: path) else {
                log("Hoes ontbreekt · " + key)
                break
            }
            covers.append(image)
        }
        let center = MPRemoteCommandCenter.shared()
        bind(center.playCommand, .play)
        bind(center.pauseCommand, .pause)
        bind(center.togglePlayPauseCommand, .toggle)
        bind(center.nextTrackCommand, .next)
        bind(center.previousTrackCommand, .previous)
        bind(center.stopCommand, .stop)
        let notifications = NotificationCenter.default
        notifications.addObserver(self, selector: #selector(routeChanged(_:)),
            name: AVAudioSession.routeChangeNotification, object: session)
        notifications.addObserver(self, selector: #selector(interrupted(_:)),
            name: AVAudioSession.interruptionNotification, object: session)
        updateOutput()
    }

    private func bind(_ command: MPRemoteCommand, _ action: Action) {
        command.isEnabled = true
        command.addTarget { [weak self] _ in
            guard let self = self else { return .commandFailed }
            let work = { self.performAction(action, external: true) }
            let ok = Thread.isMainThread ? work() : DispatchQueue.main.sync(execute: work)
            return ok ? .success : .commandFailed
        }
    }

    private func log(_ text: String) {
        let stamp = Date().formatted(date: .omitted, time: .standard)
        events = Array((["\(stamp)  \(text)"] + events).prefix(60))
    }

    private func updateOutput() {
        let ports = session.currentRoute.outputs.map { $0.portType.rawValue }
        let current = ports.isEmpty ? "Geen uitvoer" : ports.joined(separator: ", ")
        if current != output {
            output = current
            log("Uitvoer · " + current)
        }
    }

    @objc private func routeChanged(_ note: Notification) {
        let lost = (note.userInfo?[AVAudioSessionRouteChangeReasonKey] as? NSNumber)?.uintValue
            == AVAudioSession.RouteChangeReason.oldDeviceUnavailable.rawValue
        DispatchQueue.main.async {
            if self.running && !lost {
                let ports = self.session.currentRoute.outputs.map { $0.portType.rawValue }
                if ports.joined(separator: ", ") != self.output { self.suspend("Uitvoer gewijzigd") }
            }
            if lost && self.playing { self.suspend("Uitgang losgekoppeld") }
            self.updateOutput()
        }
    }

    @objc private func interrupted(_ note: Notification) {
        guard (note.userInfo?[AVAudioSessionInterruptionTypeKey] as? NSNumber)?.uintValue
                == AVAudioSession.InterruptionType.began.rawValue else { return }
        DispatchQueue.main.async { self.suspend("Onderbroken door iOS") }
    }

    private func suspend(_ reason: String) {
        finish(reason)
        audio?.pause()
        playing = false
        publish()
        log(reason)
    }

    @discardableResult
    func performAction(_ action: Action, external: Bool = false, preparing: Bool = false) -> Bool {
        if external { received += 1 }
        log((external ? "Extern · " : "App · ") + action.rawValue)
        if action == .play && running { return true }
        finish(action.rawValue)
        if action == .stop {
            audio?.stop()
            audio = nil
            playing = false
            info.nowPlayingInfo = nil
            do { try session.setActive(false, options: .notifyOthersOnDeactivation) }
            catch { log(error.localizedDescription) }
            return true
        }
        if action == .pause || (action == .toggle && playing) {
            audio?.pause()
            playing = false
            publish()
            return true
        }
        let change = action == .next || action == .previous
        let target = change ? 1 - track : track
        do {
            try session.setCategory(.playback, mode: .default)
            try session.setActive(true)
            if change || audio == nil {
                frame = nil
                currentTitle = ""
                let key = target == 0 ? "A" : "B"
                guard let url = Bundle.main.url(forResource: key, withExtension: "wav")
                    else { throw CocoaError(.fileNoSuchFile) }
                let candidate = try AVAudioPlayer(contentsOf: url)
                candidate.numberOfLoops = -1
                audio?.stop()
                audio = candidate
                track = target
            }
            guard audio?.play() == true else {
                suspend("Afspelen mislukt")
                return false
            }
            playing = true
            updateOutput()
            if !preparing { publish(); log(title) }
            return true
        } catch {
            suspend(error.localizedDescription)
            return false
        }
    }

    private func publish() {
        guard audio != nil else { return }
        var values: [String: Any] = [
            MPMediaItemPropertyTitle: title,
            MPMediaItemPropertyArtist: "MINI Proef",
            MPMediaItemPropertyAlbumTitle: "USB-test",
            MPNowPlayingInfoPropertyPlaybackRate: playing ? 1.0 : 0.0,
            MPNowPlayingInfoPropertyPlaybackQueueIndex: track,
            MPNowPlayingInfoPropertyPlaybackQueueCount: 2
        ]
        if let image = cover {
            values[MPMediaItemPropertyArtwork] = MPMediaItemArtwork(boundsSize: image.size) { _ in image }
        }
        info.nowPlayingInfo = values
    }
}


enum TestArt {
    static let size = CGSize(width: 384, height: 384)
    static let renderer: UIGraphicsImageRenderer = {
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        return UIGraphicsImageRenderer(size: size, format: format)
    }()

    static func render(number: Int, elapsed: Double, map: Bool) -> UIImage {
        renderer.image { canvas in
            let g = canvas.cgContext
            let t = CGFloat(elapsed)
            if map {
                drawMap(g, t)
            } else {
                g.setFillColor((number.isMultiple(of: 2) ? UIColor.systemIndigo : UIColor.systemOrange).cgColor)
                g.fill(CGRect(origin: .zero, size: size))
                g.setFillColor(UIColor.white.cgColor)
                let x = 155 + 126 * sin(3 * t)
                g.fillEllipse(in: CGRect(x: x, y: 82, width: 74, height: 74))
            }
            g.setFillColor(UIColor.black.withAlphaComponent(0.94).cgColor)
            g.fill(CGRect(x: 0, y: 248, width: 384, height: 136))
            let text = String(format: "%03d", number) as NSString
            let style: [NSAttributedString.Key: Any] = [
                .font: UIFont.monospacedDigitSystemFont(ofSize: 106, weight: .heavy),
                .foregroundColor: UIColor.white
            ]
            let w = text.size(withAttributes: style).width
            text.draw(at: CGPoint(x: (384 - w) / 2, y: 248), withAttributes: style)
        }
    }

    private static func drawMap(_ g: CGContext, _ t: CGFloat) {
        g.setFillColor(UIColor(red: 0.81, green: 0.86, blue: 0.88, alpha: 1).cgColor)
        g.fill(CGRect(origin: .zero, size: size))
        let travel = t * 85
        let scroll = travel.truncatingRemainder(dividingBy: 400)
        for row in -6...3 {
            for col in -1...4 {
                let x = CGFloat(col * 96) + 10 * sin(t)
                let y = CGFloat(row * 80) + scroll
                let block = CGRect(x: x, y: y, width: 86, height: 70)
                let green = (row + 2 * col).isMultiple(of: 5)
                g.setFillColor((green ? UIColor.systemGreen.withAlphaComponent(0.42) : UIColor.white).cgColor)
                g.addPath(UIBezierPath(roundedRect: block, cornerRadius: 9).cgPath)
                g.fillPath()
            }
        }
        let road = CGMutablePath()
        for y in stride(from: -20, through: 280, by: 3) {
            let ahead = 180 - CGFloat(y)
            let x = 192 + 82 * (sin((travel + ahead) / 96) - sin(travel / 96))
            let point = CGPoint(x: x, y: CGFloat(y))
            if y == -20 { road.move(to: point) } else { road.addLine(to: point) }
        }
        g.setLineJoin(.round)
        for (color, width) in [(UIColor.white, 40), (UIColor.systemBlue, 29)] {
            g.setStrokeColor(color.cgColor)
            g.setLineWidth(CGFloat(width))
            g.addPath(road)
            g.strokePath()
        }
        g.saveGState()
        g.translateBy(x: 192, y: 180)
        g.rotate(by: atan(82 / 96 * cos(travel / 96)))
        g.move(to: CGPoint(x: 0, y: -47))
        g.addLine(to: CGPoint(x: 33, y: 34))
        g.addLine(to: CGPoint(x: 0, y: 19))
        g.addLine(to: CGPoint(x: -33, y: 34))
        g.closePath()
        g.setLineWidth(7)
        g.setStrokeColor(UIColor.white.cgColor)
        g.setFillColor(UIColor.black.cgColor)
        g.drawPath(using: .fillStroke)
        g.restoreGState()
    }
}

struct Dashboard: View {
    @EnvironmentObject var p: TestPlayer
    @Environment(\.scenePhase) private var phase
    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(spacing: 14) {
                    HStack {
                        Text("MINI  /  02").font(.headline.monospaced())
                        Spacer()
                        Text(p.output).foregroundStyle(.mint).font(.subheadline)
                    }
                    if let image = p.cover {
                        Image(uiImage: image).resizable().scaledToFit().frame(maxWidth: 250)
                            .clipShape(RoundedRectangle(cornerRadius: 18))
                            .accessibilityLabel(p.title)
                    }
                    Text(p.result).font(.headline.monospacedDigit())
                    Text("Publicaties op de iPhone · MINI meten met video")
                        .font(.caption).foregroundStyle(.secondary)
                    VStack {
                        Picker("Beeld", selection: $p.map) {
                            Text("Patroon").tag(false)
                            Text("Kaart").tag(true)
                        }.pickerStyle(.segmented)
                        Picker("Doel in fps", selection: $p.targetFPS) {
                            ForEach([1, 2, 5, 10, 15, 30], id: \.self) { value in
                                Text("\(value)").tag(value)
                            }
                        }.pickerStyle(.segmented)
                        Text("Doel · \(p.targetFPS) fps").font(.caption)
                        Toggle("Titel ook wijzigen", isOn: $p.changeTitle)
                    }.disabled(p.running)
                    HStack {
                        Button(p.running ? "Bezig…" : "Start 20 s") { p.begin() }
                            .buttonStyle(.borderedProminent).disabled(p.running)
                        Button("Stop") { p.performAction(.stop) }.buttonStyle(.bordered)
                        Spacer()
                        ShareLink(item: p.report) { Label("Log", systemImage: "square.and.arrow.up") }
                            .disabled(p.running)
                    }
                    Text("Alleen geparkeerd · laag volume · gesimuleerde kaart")
                        .font(.footnote).foregroundStyle(.secondary)
                    Divider()
                    Text("Extern ontvangen · \(p.received)").bold()
                    ForEach(p.events.indices, id: \.self) { i in
                        Text(p.events[i]).font(.footnote.monospacedDigit())
                            .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }.padding()
            }
        }.preferredColorScheme(.dark).tint(.mint)
        .onChange(of: phase) { state in
            if state == .background { p.leaveScreen() }
        }
    }
}
