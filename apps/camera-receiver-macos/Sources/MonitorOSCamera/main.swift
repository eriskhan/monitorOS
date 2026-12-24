import AppKit
import CoreImage
import CoreVideo
import Foundation
import MonitorOSCameraCore
import Network

// monitoros-camera: shows the iMac camera (imac-camera, TCP 5205) in a window
// and re-serves it as MJPEG on http://127.0.0.1:5285/stream for OBS.

let cameraPort: NWEndpoint.Port = 5205
let networkQueue = DispatchQueue(label: "monitoros.camera.network")
let ciContext = CIContext()

struct Options {
    var host: String?
    var httpPort: UInt16 = 5285
}

func parseOptions() -> Options {
    var options = Options()
    var arguments = CommandLine.arguments.dropFirst().makeIterator()
    while let argument = arguments.next() {
        switch argument {
        case "--host":
            options.host = arguments.next()
        case "--http-port":
            guard let value = arguments.next().flatMap(UInt16.init), value > 0 else {
                fail("--http-port needs a port number")
            }
            options.httpPort = value
        default:
            print("""
            usage: monitoros-camera [--host fe80::...%bridge0] [--http-port 5285]
              Finds the iMac over Bonjour unless --host is given.
              OBS: Media Source, Local File off, Input http://127.0.0.1:5285/stream,
                   Input Format mpjpeg.
            """)
            exit(argument == "--help" || argument == "-h" ? 0 : 64)
        }
    }
    return options
}

func fail(_ message: String) -> Never {
    FileHandle.standardError.write(Data("monitoros-camera: \(message)\n".utf8))
    exit(64)
}

func log(_ message: String) {
    print("monitoros-camera: \(message)")
}

// MARK: Bonjour

/// Resolves the monitorOS service to its link-local address without
/// connecting to it: the video worker accepts only one client.
final class IMacResolver: NSObject, NetServiceBrowserDelegate, NetServiceDelegate {
    private let browser = NetServiceBrowser()
    private var service: NetService?
    private var completion: ((String) -> Void)?

    func resolve(_ completion: @escaping (String) -> Void) {
        self.completion = completion
        browser.delegate = self
        browser.searchForServices(ofType: "_monitoros._tcp.", inDomain: "local.")
    }

    func netServiceBrowser(_ browser: NetServiceBrowser, didFind service: NetService, moreComing: Bool) {
        self.service = service
        service.delegate = self
        service.resolve(withTimeout: 5)
    }

    func netServiceDidResolveAddress(_ sender: NetService) {
        for data in sender.addresses ?? [] {
            let host: String? = data.withUnsafeBytes { raw in
                guard raw.count >= MemoryLayout<sockaddr_in6>.size,
                      let base = raw.baseAddress else { return nil }
                let address = base.assumingMemoryBound(to: sockaddr_in6.self).pointee
                guard address.sin6_family == sa_family_t(AF_INET6) else { return nil }
                var numeric = [CChar](repeating: 0, count: Int(NI_MAXHOST))
                let result = base.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                    getnameinfo($0, socklen_t(raw.count), &numeric, socklen_t(numeric.count),
                                nil, 0, NI_NUMERICHOST)
                }
                guard result == 0 else { return nil }
                var name = [CChar](repeating: 0, count: Int(IF_NAMESIZE))
                let interface = if_indextoname(address.sin6_scope_id, &name).map { String(cString: $0) }
                return cameraHost(numericHost: String(cString: numeric), interfaceName: interface)
            }
            if let host {
                browser.stop()
                completion?(host)
                completion = nil
                return
            }
        }
    }
}

// MARK: Frames

struct CameraFrame {
    let header: CameraFrameHeader
    let payload: Data

    func image() -> CGImage? {
        switch header.codec {
        case .mjpeg:
            guard let source = CGImageSourceCreateWithData(payload as CFData, nil) else { return nil }
            return CGImageSourceCreateImageAtIndex(source, 0, nil)
        case .yuyv:
            guard let ciImage = yuyvImage() else { return nil }
            return ciContext.createCGImage(ciImage, from: ciImage.extent)
        }
    }

    func jpeg() -> Data? {
        switch header.codec {
        case .mjpeg:
            return payload
        case .yuyv:
            guard let ciImage = yuyvImage() else { return nil }
            return ciContext.jpegRepresentation(
                of: ciImage, colorSpace: CGColorSpace(name: CGColorSpace.sRGB)!,
                options: [kCGImageDestinationLossyCompressionQuality as CIImageRepresentationOption: 0.85]
            )
        }
    }

    /// V4L2 YUYV byte order (Y0 U Y1 V) is CoreVideo's 'yuvs'.
    private func yuyvImage() -> CIImage? {
        var buffer: CVPixelBuffer?
        guard CVPixelBufferCreate(nil, Int(header.width), Int(header.height),
                                  kCVPixelFormatType_422YpCbCr8_yuvs, nil, &buffer) == kCVReturnSuccess,
              let buffer else { return nil }
        CVPixelBufferLockBaseAddress(buffer, [])
        defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
        guard let destination = CVPixelBufferGetBaseAddress(buffer) else { return nil }
        let destinationStride = CVPixelBufferGetBytesPerRow(buffer)
        let rowBytes = Int(header.width) * 2
        payload.withUnsafeBytes { source in
            for row in 0..<Int(header.height) {
                memcpy(destination + row * destinationStride,
                       source.baseAddress! + row * Int(header.stride), rowBytes)
            }
        }
        return CIImage(cvPixelBuffer: buffer)
    }
}

final class CameraClient {
    private var connection: NWConnection?
    private var host = ""
    private let onFrame: (CameraFrame) -> Void

    init(onFrame: @escaping (CameraFrame) -> Void) {
        self.onFrame = onFrame
    }

    func connect(host: String) {
        self.host = host
        log("connecting to [\(host)]:\(cameraPort)")
        let connection = NWConnection(host: NWEndpoint.Host(host), port: cameraPort, using: .tcp)
        self.connection = connection
        connection.stateUpdateHandler = { [weak self] state in
            switch state {
            case .ready:
                log("connected; camera streaming")
                self?.readHeader(connection)
            case .failed(let error), .waiting(let error):
                log("connection lost: \(error)")
                self?.reconnect(after: connection)
            default:
                break
            }
        }
        connection.start(queue: networkQueue)
    }

    /// The iMac's link-local address is stable across cable replugs.
    private func reconnect(after old: NWConnection) {
        guard connection === old else { return }
        old.cancel()
        connection = nil
        networkQueue.asyncAfter(deadline: .now() + 2) { [weak self] in
            guard let self else { return }
            self.connect(host: self.host)
        }
    }

    private func readHeader(_ connection: NWConnection) {
        connection.receive(minimumIncompleteLength: CameraFrameHeader.size,
                           maximumLength: CameraFrameHeader.size) { [weak self] data, _, isComplete, error in
            guard let self, let data, error == nil,
                  let header = CameraFrameHeader(bytes: Array(data)) else {
                if error == nil { log(isComplete ? "camera closed the stream" : "invalid frame header") }
                self?.reconnect(after: connection)
                return
            }
            connection.receive(minimumIncompleteLength: Int(header.payloadSize),
                               maximumLength: Int(header.payloadSize)) { payload, _, _, error in
                guard let payload, error == nil, payload.count == Int(header.payloadSize) else {
                    self.reconnect(after: connection)
                    return
                }
                self.onFrame(CameraFrame(header: header, payload: payload))
                self.readHeader(connection)
            }
        }
    }
}

// MARK: Local MJPEG for OBS

final class MJPEGServer {
    private var clients: [ObjectIdentifier: NWConnection] = [:]

    init(port: UInt16) {
        let parameters = NWParameters.tcp
        parameters.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: NWEndpoint.Port(rawValue: port)!)
        guard let listener = try? NWListener(using: parameters) else {
            fail("cannot listen on 127.0.0.1:\(port)")
        }
        listener.newConnectionHandler = { [weak self] connection in
            connection.start(queue: networkQueue)
            // Any request path works; read it once, then stream.
            connection.receive(minimumIncompleteLength: 1, maximumLength: 4096) { _, _, _, error in
                guard error == nil else { connection.cancel(); return }
                connection.send(content: MJPEGHTTP.responseHeader, completion: .contentProcessed { _ in })
                self?.clients[ObjectIdentifier(connection)] = connection
                log("OBS/browser connected to the MJPEG stream")
            }
        }
        listener.start(queue: networkQueue)
        log("MJPEG for OBS on http://127.0.0.1:\(port)/stream")
    }

    var hasClients: Bool { !clients.isEmpty }

    func publish(_ jpeg: Data) {
        let part = MJPEGHTTP.part(jpeg: jpeg)
        for (key, connection) in clients {
            connection.send(content: part, completion: .contentProcessed { [weak self] error in
                if error != nil {
                    connection.cancel()
                    networkQueue.async { self?.clients[key] = nil }
                }
            })
        }
    }
}

// MARK: Window

final class PreviewView: NSView {
    override init(frame: NSRect) {
        super.init(frame: frame)
        wantsLayer = true
        layer?.backgroundColor = NSColor.black.cgColor
        layer?.contentsGravity = .resizeAspect
    }

    required init?(coder: NSCoder) { nil }

    func show(_ image: CGImage) {
        layer?.contents = image
    }
}

setvbuf(stdout, nil, _IOLBF, 0) // keep logs live when redirected to a file
let options = parseOptions()
let application = NSApplication.shared
application.setActivationPolicy(.regular)

let preview = PreviewView(frame: NSRect(x: 0, y: 0, width: 960, height: 540))
let window = NSWindow(contentRect: preview.frame,
                      styleMask: [.titled, .closable, .resizable, .miniaturizable],
                      backing: .buffered, defer: false)
window.title = "iMac Camera"
window.contentView = preview
window.center()
window.makeKeyAndOrderFront(nil)

final class AppDelegate: NSObject, NSApplicationDelegate {
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
}
let delegate = AppDelegate()
application.delegate = delegate

let server = MJPEGServer(port: options.httpPort)
var lastStats = Date()
var framesSinceStats = 0
let client = CameraClient { frame in
    // Network queue: JPEG only when someone is watching the local stream.
    if server.hasClients, let jpeg = frame.jpeg() {
        server.publish(jpeg)
    }
    framesSinceStats += 1
    if Date().timeIntervalSince(lastStats) >= 10 {
        log("\(frame.header.width)x\(frame.header.height) \(frame.header.codec) \(framesSinceStats / 10) fps")
        framesSinceStats = 0
        lastStats = Date()
    }
    guard let image = frame.image() else { return }
    DispatchQueue.main.async { preview.show(image) }
}

let resolver = IMacResolver()
if let host = options.host {
    networkQueue.async { client.connect(host: host) }
} else {
    log("looking for the iMac over Bonjour (_monitoros._tcp)")
    resolver.resolve { host in
        networkQueue.async { client.connect(host: host) }
    }
}

application.activate(ignoringOtherApps: true)
application.run()
