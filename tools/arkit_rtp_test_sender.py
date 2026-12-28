# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

"""Stand-in for the MikanARStreamer app's video stream.

Sends what the phone sends on an ARKit video source's base port: H.264 over
RTP, with the camera pose, the intrinsics, the frame sequence number, and the
capture time riding in an RTP header extension on every packet. The picture is
a GStreamer test pattern and the pose is a slow sideways sweep, so both a
frozen frame and a frozen pose are visible in the editor.

Useful for exercising the ARKit receive path without a device on the bench:

    build/bin/Mikan -automationServer
    python3 tools/arkit_rtp_test_sender.py --port 5000

Needs GStreamer with its x264 encoder and the Python GObject bindings
(python3-gi and gir1.2-gstreamer-1.0 on Debian and Ubuntu), from the system's
Python rather than the repo's .venv.

The header extension mirrors ARKitWireProtocol.h's ARKitPoseInRTPPayload, and
with --legacy its 12 byte ARKitRTPExtensionPayload. Keep the two in step.
"""
import argparse
import math
import socket
import struct
import sys
import time

import gi

gi.require_version("Gst", "1.0")
from gi.repository import Gst  # noqa: E402

# ARKitRTPHeaderExtension.h's kARKitRTPHeaderExtensionId
EXTENSION_ID = 1
# RFC 5285's "defined by profile" value for the two-byte header form, appbits zero
TWO_BYTE_PROFILE = 0x1000
# RFC 5285's value for the one-byte header form
ONE_BYTE_PROFILE = 0xBEDE


def build_pose_payload(frame_seq, timestamp_us, sweep_meters, width, height):
    """ARKitPoseInRTPPayload: 100 bytes, big endian."""
    # Row-major camera-to-world: identity rotation, translated along x
    transform = [
        1.0, 0.0, 0.0, sweep_meters,
        0.0, 1.0, 0.0, 1.5,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    ]
    focal_length = float(width)
    return struct.pack(
        ">IQ16f6f",
        frame_seq,
        timestamp_us,
        *transform,
        focal_length,
        focal_length,
        width / 2.0,
        height / 2.0,
        float(width),
        float(height),
    )


def build_legacy_payload(frame_seq, timestamp_us):
    """ARKitRTPExtensionPayload: 12 bytes, big endian, no pose."""
    return struct.pack(">IQ", frame_seq, timestamp_us)


def build_extension(payload):
    """The RTP header extension block holding one element with the payload."""
    if len(payload) <= 16:
        # One-byte form: id in the high nibble, length minus one in the low
        profile = ONE_BYTE_PROFILE
        element = bytes([(EXTENSION_ID << 4) | (len(payload) - 1)]) + payload
    else:
        profile = TWO_BYTE_PROFILE
        element = bytes([EXTENSION_ID, len(payload)]) + payload

    # The block's length is counted in 32 bit words, so the elements are padded
    element += b"\x00" * (-len(element) % 4)
    return struct.pack(">HH", profile, len(element) // 4) + element


def add_extension(packet, extension):
    """Insert the extension after the RTP fixed header and its CSRC list."""
    csrc_count = packet[0] & 0x0F
    header_length = 12 + 4 * csrc_count
    first_byte = packet[0] | 0x10  # The X bit: an extension follows the header
    return bytes([first_byte]) + packet[1:header_length] + extension + packet[header_length:]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--host", default="127.0.0.1", help="where the editor runs")
    parser.add_argument("--port", type=int, default=5000, help="the ARKit video source's base port")
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--fps", type=int, default=30)
    parser.add_argument("--bitrate", type=int, default=4000, help="kbit/s")
    parser.add_argument(
        "--pattern",
        default="ball",
        help="the videotestsrc pattern. smpte has its color bars at the top running white to blue from the left, "
        "which shows a flipped or mirrored picture",
    )
    parser.add_argument("--duration", type=float, default=0.0, help="seconds to send for, 0 for until interrupted")
    parser.add_argument("--legacy", action="store_true", help="send the 12 byte extension with no pose")
    parser.add_argument("--no-extension", action="store_true", help="send plain RTP, as a sender that is not the app would")
    args = parser.parse_args()

    Gst.init(None)

    # Constrained baseline 4:2:0 is what every software H.264 decoder accepts
    pipeline = Gst.parse_launch(
        f"videotestsrc is-live=true pattern={args.pattern} ! "
        f"video/x-raw,format=I420,width={args.width},height={args.height},framerate={args.fps}/1 ! "
        f"x264enc tune=zerolatency speed-preset=ultrafast key-int-max={args.fps} bitrate={args.bitrate} ! "
        f"video/x-h264,profile=constrained-baseline ! "
        f"rtph264pay pt=96 mtu=1200 config-interval=1 ! "
        f"appsink name=sink emit-signals=false sync=false max-buffers=256"
    )
    sink = pipeline.get_by_name("sink")
    pipeline.set_state(Gst.State.PLAYING)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    destination = (args.host, args.port)

    print(f"sending {args.width}x{args.height}@{args.fps} H.264 RTP to {args.host}:{args.port}", flush=True)

    start_time = time.monotonic()
    frame_seq = 0
    last_rtp_timestamp = None
    extension = b""
    packets_sent = 0

    try:
        while args.duration <= 0.0 or time.monotonic() - start_time < args.duration:
            sample = sink.emit("try-pull-sample", Gst.SECOND)
            if sample is None:
                if sink.get_property("eos"):
                    break
                continue

            buffer = sample.get_buffer()
            packet = buffer.extract_dup(0, buffer.get_size())
            if len(packet) < 12:
                continue

            # Every packet of one frame carries the same RTP timestamp, and the
            # app stamps them all with that frame's sequence number and pose
            rtp_timestamp = struct.unpack(">I", packet[4:8])[0]
            if rtp_timestamp != last_rtp_timestamp:
                last_rtp_timestamp = rtp_timestamp
                frame_seq += 1

                elapsed = time.monotonic() - start_time
                timestamp_us = int(elapsed * 1_000_000)
                if args.legacy:
                    payload = build_legacy_payload(frame_seq, timestamp_us)
                else:
                    sweep_meters = 0.5 * math.sin(elapsed)
                    payload = build_pose_payload(frame_seq, timestamp_us, sweep_meters, args.width, args.height)
                extension = build_extension(payload)

            if not args.no_extension:
                packet = add_extension(packet, extension)

            sock.sendto(packet, destination)
            packets_sent += 1
    except KeyboardInterrupt:
        pass
    finally:
        pipeline.set_state(Gst.State.NULL)

    print(f"sent {frame_seq} frame(s) in {packets_sent} packet(s)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
