"""Read character frames and RGB24 output from the NPC devices."""

FRAME_START = b"\x1b[0;0H"
WIDTH = 128
HEIGHT = 60
PALETTE = frozenset(b"o. *O0@#")
RGB_WIDTH = 256
RGB_HEIGHT = 240
RGB_FRAME_BYTES = RGB_WIDTH * RGB_HEIGHT * 3


def iter_rgb_frames(stream):
    while frame := stream.read(RGB_FRAME_BYTES):
        if len(frame) != RGB_FRAME_BYTES:
            raise ValueError(f"Incomplete RGB frame ({len(frame)} of {RGB_FRAME_BYTES} bytes)")
        yield frame


def iter_frames(stream):
    rows = None
    for raw in stream:
        if FRAME_START in raw:
            rows = []
            raw = raw.split(FRAME_START, 1)[1]
        if rows is None:
            continue
        row = raw.rstrip(b"\r\n")
        if len(row) != WIDTH or not set(row) <= PALETTE:
            rows = None
            continue
        rows.append(row)
        if len(rows) == HEIGHT:
            yield b"\n".join(rows)
            rows = None
