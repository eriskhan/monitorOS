import Foundation

/// MOSCAM01 frame header, as sent by imac-camera (all fields big-endian).
public struct CameraFrameHeader: Equatable {
    public static let magic = Array("MOSCAM01".utf8)
    public static let size = 48
    public static let maxPayload = 16 * 1024 * 1024

    public enum Codec: UInt32 {
        case mjpeg = 1
        case yuyv = 2
    }

    public var frameID: UInt64
    public var timestampNanos: UInt64
    public var width: UInt32
    public var height: UInt32
    public var codec: Codec
    public var stride: UInt32
    public var payloadSize: UInt32

    public init(frameID: UInt64, timestampNanos: UInt64, width: UInt32,
                height: UInt32, codec: Codec, stride: UInt32, payloadSize: UInt32) {
        self.frameID = frameID
        self.timestampNanos = timestampNanos
        self.width = width
        self.height = height
        self.codec = codec
        self.stride = stride
        self.payloadSize = payloadSize
    }

    /// Same validation as the iMac side: anything else drops the connection.
    public init?(bytes: [UInt8]) {
        guard bytes.count == Self.size,
              Array(bytes[0..<8]) == Self.magic,
              Self.be32(bytes, 8) == UInt32(Self.size),
              let codec = Codec(rawValue: Self.be32(bytes, 36)) else {
            return nil
        }
        frameID = Self.be64(bytes, 12)
        timestampNanos = Self.be64(bytes, 20)
        width = Self.be32(bytes, 28)
        height = Self.be32(bytes, 32)
        self.codec = codec
        stride = Self.be32(bytes, 40)
        payloadSize = Self.be32(bytes, 44)

        guard width > 0, height > 0, payloadSize > 0,
              payloadSize <= UInt32(Self.maxPayload) else {
            return nil
        }
        switch codec {
        case .mjpeg:
            guard stride == 0 else { return nil }
        case .yuyv:
            guard UInt64(stride) >= UInt64(width) * 2,
                  UInt64(stride) * UInt64(height) == UInt64(payloadSize) else {
                return nil
            }
        }
    }

    public func encoded() -> [UInt8] {
        var bytes = Self.magic
        Self.append(UInt32(Self.size), to: &bytes)
        Self.append(frameID, to: &bytes)
        Self.append(timestampNanos, to: &bytes)
        Self.append(width, to: &bytes)
        Self.append(height, to: &bytes)
        Self.append(codec.rawValue, to: &bytes)
        Self.append(stride, to: &bytes)
        Self.append(payloadSize, to: &bytes)
        return bytes
    }

    private static func be32(_ bytes: [UInt8], _ offset: Int) -> UInt32 {
        bytes[offset..<offset + 4].reduce(0) { $0 << 8 | UInt32($1) }
    }

    private static func be64(_ bytes: [UInt8], _ offset: Int) -> UInt64 {
        bytes[offset..<offset + 8].reduce(0) { $0 << 8 | UInt64($1) }
    }

    private static func append<T: FixedWidthInteger>(_ value: T, to bytes: inout [UInt8]) {
        withUnsafeBytes(of: value.bigEndian) { bytes.append(contentsOf: $0) }
    }
}

/// multipart/x-mixed-replace framing that OBS (FFmpeg mpjpeg demuxer) and
/// browsers read as an MJPEG stream.
public enum MJPEGHTTP {
    public static let boundary = "monitoroscamera"

    public static let responseHeader = Data(
        ("HTTP/1.1 200 OK\r\n"
            + "Content-Type: multipart/x-mixed-replace; boundary=\(boundary)\r\n"
            + "Cache-Control: no-cache\r\n"
            + "Connection: close\r\n\r\n").utf8
    )

    public static func part(jpeg: Data) -> Data {
        var data = Data(
            ("--\(boundary)\r\n"
                + "Content-Type: image/jpeg\r\n"
                + "Content-Length: \(jpeg.count)\r\n\r\n").utf8
        )
        data.append(jpeg)
        data.append(Data("\r\n".utf8))
        return data
    }
}

/// Turns a Bonjour-resolved address into the camera endpoint host. Only IPv6
/// link-local with an interface scope is accepted, like the monitorOS helper.
public func cameraHost(numericHost: String, interfaceName: String?) -> String? {
    let bare = numericHost.split(separator: "%", maxSplits: 1).first.map(String.init) ?? ""
    guard bare.lowercased().hasPrefix("fe80:"),
          let interfaceName, !interfaceName.isEmpty else {
        return nil
    }
    return "\(bare)%\(interfaceName)"
}
