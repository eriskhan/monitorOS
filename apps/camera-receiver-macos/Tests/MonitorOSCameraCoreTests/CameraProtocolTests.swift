import XCTest
@testable import MonitorOSCameraCore

final class CameraProtocolTests: XCTestCase {
    private let yuyv = CameraFrameHeader(
        frameID: 7, timestampNanos: 123_456_789, width: 1280, height: 720,
        codec: .yuyv, stride: 2560, payloadSize: 2560 * 720
    )

    func testHeaderRoundTripMatchesTheIMacLayout() {
        let bytes = yuyv.encoded()
        XCTAssertEqual(bytes.count, CameraFrameHeader.size)
        // Same first 12 bytes the C self-test checks: magic + size 48.
        XCTAssertEqual(Array(bytes[0..<12]), Array("MOSCAM01".utf8) + [0, 0, 0, 0x30])
        XCTAssertEqual(CameraFrameHeader(bytes: bytes), yuyv)
    }

    func testRejectsMalformedHeaders() {
        var bytes = yuyv.encoded()
        bytes[7] = UInt8(ascii: "2")
        XCTAssertNil(CameraFrameHeader(bytes: bytes))

        var shortStride = yuyv
        shortStride.stride = 100
        XCTAssertNil(CameraFrameHeader(bytes: shortStride.encoded()))

        var huge = yuyv
        huge.codec = .mjpeg
        huge.stride = 0
        huge.payloadSize = UInt32(CameraFrameHeader.maxPayload + 1)
        XCTAssertNil(CameraFrameHeader(bytes: huge.encoded()))

        var unknownCodec = yuyv.encoded()
        unknownCodec[39] = 9
        XCTAssertNil(CameraFrameHeader(bytes: unknownCodec))
        XCTAssertNil(CameraFrameHeader(bytes: Array(yuyv.encoded().dropLast())))
    }

    func testMJPEGPartFraming() {
        let part = MJPEGHTTP.part(jpeg: Data([0xff, 0xd8, 0xff, 0xd9]))
        let text = String(decoding: part.dropLast(6), as: UTF8.self)
        XCTAssertTrue(text.hasPrefix("--monitoroscamera\r\nContent-Type: image/jpeg\r\nContent-Length: 4\r\n\r\n"))
        XCTAssertEqual(Array(part.suffix(6)), [0xff, 0xd8, 0xff, 0xd9, 0x0d, 0x0a])
        let header = String(decoding: MJPEGHTTP.responseHeader, as: UTF8.self)
        XCTAssertTrue(header.contains("multipart/x-mixed-replace; boundary=monitoroscamera"))
    }

    func testOnlyScopedLinkLocalHostsAreUsed() {
        XCTAssertEqual(cameraHost(numericHost: "fe80::1234%en5", interfaceName: "bridge0"), "fe80::1234%bridge0")
        XCTAssertEqual(cameraHost(numericHost: "FE80::1", interfaceName: "en5"), "FE80::1%en5")
        XCTAssertNil(cameraHost(numericHost: "169.254.1.2", interfaceName: "bridge0"))
        XCTAssertNil(cameraHost(numericHost: "fe80::1", interfaceName: nil))
        XCTAssertNil(cameraHost(numericHost: "2001:db8::1", interfaceName: "en0"))
    }
}
